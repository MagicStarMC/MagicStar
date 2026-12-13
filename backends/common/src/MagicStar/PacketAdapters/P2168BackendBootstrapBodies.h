#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/Common/VarUInt.h"
#include "MagicStar/PacketAdapters/BootstrapControl.h"
#include "MagicStar/PacketAdapters/NetworkNbtReader.h"
#include "MagicStar/PacketAdapters/ResourcePackReader.h"

namespace magicstar::packet_adapters {

enum class P2168BootstrapBodyStatus { Valid, Malformed, Unsupported, TooLarge };

namespace detail {

inline constexpr std::size_t kP2168ActorCatalogBodyBudget = 1024 * 1024;
inline constexpr std::size_t kP2168BiomeCatalogBodyBudget = 64 * 1024;
inline constexpr std::size_t kP2168ChestBlockActorBodyBudget = 1024;

[[nodiscard]] inline P2168BootstrapBodyStatus ValidateP2168LatencyBody(std::string_view body) {
    PacketCursor cursor(body);
    cursor.little64();
    cursor.boolean();
    return cursor.finished() ? P2168BootstrapBodyStatus::Valid : P2168BootstrapBodyStatus::Malformed;
}

template <typename Reader>
[[nodiscard]] inline P2168BootstrapBodyStatus ValidateP2168BootstrapPackBody(
    std::string_view body, Reader read,
    std::size_t budget = kResourcePackBodyBudget) {
    using Status = P2168BootstrapBodyStatus;
    if (body.size() > budget) return Status::TooLarge;
    return read(body) ? Status::Valid : Status::Malformed;
}

[[nodiscard]] inline P2168BootstrapBodyStatus ValidateP2168ChunkPublisherBody(
    std::string_view body) {
    using Status = P2168BootstrapBodyStatus;
    PacketCursor cursor(body);
    cursor.signed32();
    cursor.signed32();
    cursor.signed32();
    cursor.var32(); // Radius in blocks.
    const auto chunkCount = cursor.little32();
    if (!cursor.valid()) return Status::Malformed;
    // Bound work independently of the protocol's 32-bit count field.
    if (chunkCount > 9216) return Status::TooLarge;
    const auto count = cursor.count(chunkCount, 2);
    for (std::uint32_t index = 0; index < count && cursor.valid(); ++index) {
        cursor.signed32(); // Z
        cursor.signed32(); // X
    }
    return cursor.finished() ? Status::Valid : Status::Malformed;
}

[[nodiscard]] inline P2168BootstrapBodyStatus ValidateP2168ChestBlockActorBody(std::string_view body) {
    using Status = P2168BootstrapBodyStatus;
    if (body.size() > kP2168ChestBlockActorBodyBudget) return Status::TooLarge;

    PacketCursor cursor(body);
    const std::array expectedValues{cursor.signed32(), cursor.signed32(), cursor.signed32(), std::int32_t{0}};
    if (cursor.byte() != 10) return Status::Malformed;
    bool supported = cursor.readString().empty();
    constexpr std::array<std::string_view, 5> keys{"x", "y", "z", "BlockEntityVersion", "id"};
    std::array<bool, keys.size()> seen{};
    while (cursor.valid()) {
        const auto type = cursor.byte();
        if (type == 0) break;
        const auto key = cursor.readString();
        const auto field = std::ranges::find(keys, key);
        const auto index = static_cast<std::size_t>(field - keys.begin());
        const bool isId = key == "id";
        if (field == keys.end() || type != (isId ? 8 : 3)) {
            // Only the native chest presentation profile has a verified target meaning.
            if (!ReadNetworkNbtPayload<11>(cursor, type, 1)) return Status::Malformed;
            supported = false;
            continue;
        }
        const bool matches = isId ? cursor.readString() == "Chest" : cursor.signed32() == expectedValues[index];
        supported = supported && !seen[index] && matches;
        seen[index] = true;
    }
    if (!cursor.finished()) return Status::Malformed;
    return supported && std::ranges::all_of(seen, [](bool present) { return present; })
               ? Status::Valid : Status::Unsupported;
}

[[nodiscard]] inline P2168BootstrapBodyStatus ValidateP2168BiomeCatalogBody(std::string_view body) {
    using Status = P2168BootstrapBodyStatus;
    if (body.size() > kP2168BiomeCatalogBodyBudget) return Status::TooLarge;

    PacketCursor cursor(body);
    constexpr std::size_t fixedBiomeBytes = 31;
    const auto biomeCount = cursor.count(cursor.var32(), fixedBiomeBytes);
    if (biomeCount == 0) return Status::Malformed;
    std::vector<std::uint16_t> biomeNameIndices;
    biomeNameIndices.reserve(biomeCount);
    std::uint16_t highestTagIndex = 0;
    for (std::uint32_t index = 0; index < biomeCount; ++index) {
        const auto nameIndex = cursor.little16();
        const auto biomeId = cursor.little16();
        for (unsigned field = 0; field < 5; ++field) cursor.finiteFloat();
        cursor.little32(); // Water color.
        cursor.boolean(); // Rain.
        if (cursor.boolean()) {
            const auto tagCount = cursor.count(cursor.var32(), sizeof(std::uint16_t));
            for (std::uint32_t tag = 0; tag < tagCount; ++tag) {
                highestTagIndex = std::max(highestTagIndex, cursor.little16());
            }
        }
        const auto hasGeneration = cursor.boolean();
        if (!cursor.valid() || nameIndex > std::numeric_limits<std::int16_t>::max()) return Status::Malformed;
        // Only the name-bound catalog is shared. Generation branches can reference backend block IDs.
        if (biomeId != std::numeric_limits<std::uint16_t>::max() || hasGeneration) return Status::Unsupported;
        biomeNameIndices.push_back(nameIndex);
    }

    const auto dictionaryCount = cursor.count(cursor.var32(), 1);
    if (highestTagIndex >= dictionaryCount) return Status::Malformed;
    std::vector<std::string_view> dictionary;
    dictionary.reserve(dictionaryCount);
    for (std::uint32_t index = 0; index < dictionaryCount && cursor.valid(); ++index) {
        dictionary.push_back(cursor.readString());
    }
    if (!cursor.finished()) return Status::Malformed;

    std::vector<std::string_view> biomeNames;
    biomeNames.reserve(biomeCount);
    for (const auto nameIndex : biomeNameIndices) {
        if (nameIndex >= dictionary.size() || dictionary[nameIndex].empty()) return Status::Malformed;
        biomeNames.push_back(dictionary[nameIndex]);
    }
    std::sort(biomeNames.begin(), biomeNames.end());
    return std::adjacent_find(biomeNames.begin(), biomeNames.end()) == biomeNames.end()
               ? Status::Valid : Status::Malformed;
}

} // namespace detail

// Validate unchanged shared layouts from the 2168 backend to a 2225 client.
[[nodiscard]] inline P2168BootstrapBodyStatus ValidateP2168BackendBootstrapEgressBody(
    std::uint32_t packetId, std::string_view body) {
    using Status = P2168BootstrapBodyStatus;
    switch (packetId) {
    case 2:  // PlayStatus has a big-endian int32 discriminant.
        if (body.size() != 4) return Status::Malformed;
        return body[0] == '\0' && body[1] == '\0' && body[2] == '\0' &&
                   static_cast<std::uint8_t>(body[3]) <= 9
                   ? Status::Valid : Status::Unsupported;
    case 6:  // ResourcePacksInfo
        return detail::ValidateP2168BootstrapPackBody(body, ReadResourcePacksInfo);
    case 7:  // ResourcePackStack
        return detail::ValidateP2168BootstrapPackBody(body, ReadResourcePackStack);
    case 10:  // SetTime
    case 70: {  // ChunkRadiusUpdated
        detail::PacketCursor cursor(body);
        cursor.signed32();
        return cursor.finished() ? Status::Valid : Status::Malformed;
    }
    case 26: {  // BlockEvent
        detail::PacketCursor cursor(body);
        cursor.vars(3);  // Block position.
        const auto type = cursor.signed32();
        const auto state = cursor.signed32();
        if (!cursor.finished()) return Status::Malformed;
        constexpr std::int32_t changeChestState = 1;
        return type == changeChestState && (state == 0 || state == 1) ? Status::Valid : Status::Unsupported;
    }
    case 45: {  // Respawn
        const auto respawn = ReadBootstrapRespawn(body);
        if (!respawn) return Status::Malformed;
        return respawn->state <= 1 ? Status::Valid : Status::Unsupported;
    }
    case 46: {  // ContainerOpen
        detail::PacketCursor cursor(body);
        cursor.byte(); // Window ID.
        const auto type = static_cast<std::int8_t>(cursor.byte());
        cursor.vars(3); // Block position.
        cursor.signed64(); // Container actor's unique ID.
        if (!cursor.finished()) return Status::Malformed;
        return IsP2168ContainerType(type) ? Status::Valid : Status::Unsupported;
    }
    case 47:  // ContainerClose
        return ValidateP2168ContainerClose(body) ? Status::Valid : Status::Malformed;
    case 56:  // BlockActorData
        return detail::ValidateP2168ChestBlockActorBody(body);
    case 59: {  // SetCommandsEnabled
        detail::PacketCursor cursor(body);
        cursor.boolean();
        return cursor.finished() ? Status::Valid : Status::Malformed;
    }
    case 60: {  // SetDifficulty
        detail::PacketCursor cursor(body);
        const auto difficulty = cursor.var32();
        if (!cursor.finished()) return Status::Malformed;
        return difficulty <= 3 ? Status::Valid : Status::Unsupported;
    }
    case 82:  // ResourcePackDataInfo
        return detail::ValidateP2168BootstrapPackBody(body, ReadResourcePackDataInfo);
    case 83:  // ResourcePackChunkData
        return detail::ValidateP2168BootstrapPackBody(
            body, ReadResourcePackChunkData, kResourcePackChunkBodyBudget);
    case 115:  // NetworkStackLatency
        return detail::ValidateP2168LatencyBody(body);
    case 119: {  // AvailableActorIdentifiers
        if (body.size() > detail::kP2168ActorCatalogBodyBudget) return Status::TooLarge;
        detail::PacketCursor cursor(body);
        return detail::ReadNetworkNbtCompound(cursor) && cursor.finished() ? Status::Valid : Status::Malformed;
    }
    case 121:  // NetworkChunkPublisherUpdate
        return detail::ValidateP2168ChunkPublisherBody(body);
    case 122:  // BiomeDefinitionList
        return detail::ValidateP2168BiomeCatalogBody(body);
    case 161: {  // CorrectPlayerMovePrediction
        detail::PacketCursor cursor(body);
        const auto predictionType = cursor.byte();
        for (unsigned field = 0; field < 8; ++field) cursor.finiteFloat();
        const auto hasVehicleAngularVelocity = cursor.boolean();
        if (hasVehicleAngularVelocity) cursor.finiteFloat();
        cursor.boolean();  // On ground.
        cursor.var64();  // Corrected input tick.
        if (!cursor.finished()) return Status::Malformed;
        constexpr std::uint8_t playerPrediction = 0;
        return predictionType == playerPrediction && !hasVehicleAngularVelocity ? Status::Valid : Status::Unsupported;
    }
    default:
        return Status::Unsupported;
    }
}

[[nodiscard]] inline P2168BootstrapBodyStatus ConvertP2225OpenInventoryForP2168(
    std::string_view body, std::uint64_t player_runtime_id, std::string& output) {
    using Status = P2168BootstrapBodyStatus;
    detail::PacketCursor cursor(body);
    const auto action = cursor.byte();
    const auto target = cursor.var64();
    const auto hasPosition = cursor.boolean();
    if (hasPosition) {
        for (unsigned axis = 0; axis < 3; ++axis) cursor.finiteFloat();
    }
    if (!cursor.finished()) return Status::Malformed;

    // The 2168 handler needs an explicit self target, even when the client sends zero.
    constexpr std::uint8_t openInventory = 6;
    if (action != openInventory || hasPosition || player_runtime_id == 0 ||
        (target != 0 && target != player_runtime_id)) {
        return Status::Unsupported;
    }

    std::string converted(1, static_cast<char>(openInventory));
    binary::appendVarUInt(converted, player_runtime_id);
    converted.push_back('\0');
    output.swap(converted);
    return Status::Valid;
}

// The native caller checks that an initialized runtime ID belongs to the session.
[[nodiscard]] inline P2168BootstrapBodyStatus ValidateP2225BackendBootstrapIngressBodyForP2168(
    std::uint32_t packetId, std::string_view body) {
    using Status = P2168BootstrapBodyStatus;
    switch (packetId) {
    case 8:  // ResourcePackClientResponse
        return detail::ValidateP2168BootstrapPackBody(body, ReadResourcePackResponse);
    case 45: {  // Respawn
        const auto respawn = ReadBootstrapRespawn(body);
        if (!respawn) return Status::Malformed;
        return respawn->state == 2 && respawn->player_runtime_id != 0 ? Status::Valid : Status::Unsupported;
    }
    case 47:  // ContainerClose
        if (!ValidateP2168ContainerClose(body)) return Status::Malformed;
        // Only BDS can initiate a server-side close.
        return body[2] == '\0' ? Status::Valid : Status::Unsupported;
    case 69: {  // RequestChunkRadius
        detail::PacketCursor cursor(body);
        cursor.signed32();
        cursor.byte(); // Maximum radius.
        return cursor.finished() ? Status::Valid : Status::Malformed;
    }
    case 84:  // ResourcePackChunkRequest
        return detail::ValidateP2168BootstrapPackBody(body, ReadResourcePackChunkRequest);
    case 113: {  // SetLocalPlayerAsInitialized
        detail::PacketCursor cursor(body);
        const auto runtimeId = cursor.var64();
        return cursor.finished() && runtimeId != 0 ? Status::Valid : Status::Malformed;
    }
    case 115:  // NetworkStackLatency
        return detail::ValidateP2168LatencyBody(body);
    case 129: {  // ClientCacheStatus
        detail::PacketCursor cursor(body);
        const auto enabled = cursor.boolean();
        if (!cursor.finished()) return Status::Malformed;
        // The 2168 chunk converters require the client cache to be disabled.
        return enabled ? Status::Unsupported : Status::Valid;
    }
    case 312: {  // ServerboundLoadingScreen
        detail::PacketCursor cursor(body);
        const auto type = cursor.signed32();
        if (cursor.boolean()) cursor.little32();  // The native handler owns loading screen IDs.
        if (!cursor.finished()) return Status::Malformed;
        return type >= 0 && type <= 2 ? Status::Valid : Status::Unsupported;
    }
    case 340:  // ResourcePacksReadyForValidation
        return body.empty() ? Status::Valid : Status::Malformed;
    default:
        return Status::Unsupported;
    }
}

} // namespace magicstar::packet_adapters
