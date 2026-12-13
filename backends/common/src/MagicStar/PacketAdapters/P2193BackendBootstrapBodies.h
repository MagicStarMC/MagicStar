#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/NetworkNbtReader.h"
#include "MagicStar/PacketAdapters/P2225Actor.h"
#include "MagicStar/PacketAdapters/P2225LegacyLevelEvent.h"
#include "MagicStar/PacketAdapters/ResourcePackReader.h"

namespace magicstar::packet_adapters {
namespace detail {

inline constexpr std::size_t kP2193BootstrapNbtBodyBudget = 1024 * 1024;
inline constexpr std::size_t kP2193BootstrapWorldBodyBudget = 1024 * 1024;
inline constexpr std::uint32_t kP2193PublisherSavedChunkLimit = 9216;

[[nodiscard]] inline bool ValidateP2193Difficulty(std::string_view body) {
    PacketCursor cursor(body);
    return cursor.var32() <= 3 && cursor.finished();
}

[[nodiscard]] inline bool ValidateP2193NetworkStackLatency(std::string_view body) {
    PacketCursor cursor(body);
    (void)cursor.little64();
    (void)cursor.boolean();
    return cursor.finished();
}

[[nodiscard]] inline bool ValidateP2193ChangeDimension(std::string_view body) {
    PacketCursor cursor(body);
    const auto dimension = cursor.signed32();
    // The shared dimension IDs are Overworld, Nether and End.
    if (dimension < 0 || dimension > 2) return false;
    for (unsigned axis = 0; axis < 3; ++axis) (void)cursor.finiteFloat();
    (void)cursor.boolean();  // Respawn.
    if (cursor.boolean()) (void)cursor.little32();  // Loading screen ID.
    return cursor.finished();
}

[[nodiscard]] inline bool ValidateP2193NetworkChunkPublisherUpdate(std::string_view body) {
    PacketCursor cursor(body);
    cursor.vars(3);  // ZigZag block position.
    (void)cursor.var32();  // Radius in blocks.
    const auto savedChunks = cursor.count(cursor.little32(), 2);
    if (savedChunks > kP2193PublisherSavedChunkLimit) return false;
    for (std::uint32_t index = 0; index < savedChunks && cursor.valid(); ++index) {
        cursor.vars(2);  // ZigZag chunk X and Z.
    }
    return cursor.finished();
}

[[nodiscard]] inline bool ReadP2193VoxelShape(PacketCursor& cursor) {
    const std::array dimensions{cursor.byte(), cursor.byte(), cursor.byte()};
    const auto cellCount = std::uint32_t{dimensions[0]} * dimensions[1] * dimensions[2];
    // Storage is a bit per cell. Each axis carries the grid's boundary coordinates.
    const auto storageSize = cursor.var32();
    if (storageSize != (cellCount + 7) / 8) return false;
    const auto storage = cursor.readBytes(storageSize);
    if (!cursor.valid()) return false;
    const auto remainingBits = cellCount % 8;
    if (remainingBits != 0 && (static_cast<std::uint8_t>(storage.back()) >> remainingBits) != 0) {
        return false;
    }
    for (auto dimension : dimensions) {
        const auto coordinateCount = cursor.count(cursor.var32(), 4);
        if (coordinateCount != std::uint32_t{dimension} + 1) return false;
        auto previous = cursor.finiteFloat();
        for (std::uint32_t index = 1; index < coordinateCount && cursor.valid(); ++index) {
            const auto coordinate = cursor.finiteFloat();
            if (coordinate <= previous) return false;
            previous = coordinate;
        }
    }
    return cursor.valid();
}

[[nodiscard]] inline bool ValidateP2193VoxelShapes(std::string_view body) {
    if (body.size() > kP2193BootstrapWorldBodyBudget) return false;
    PacketCursor cursor(body);
    const auto shapes = cursor.count(cursor.var32(), 19);
    for (std::uint32_t index = 0; index < shapes; ++index) {
        if (!ReadP2193VoxelShape(cursor)) return false;
    }
    const auto names = cursor.count(cursor.var32(), 4);
    for (std::uint32_t index = 0; index < names; ++index) {
        if (cursor.readString().empty() || cursor.little16() >= shapes) return false;
    }
    const auto customShapes = cursor.little16();
    return customShapes <= shapes && cursor.finished();
}

inline void ReadP2193TimeMarkers(PacketCursor& cursor) {
    const auto markers = cursor.count(cursor.var32(), 4);
    for (std::uint32_t index = 0; index < markers && cursor.valid(); ++index) {
        (void)cursor.var64();  // Marker ID.
        cursor.string();
        (void)cursor.signed32();  // Time.
        if (cursor.boolean()) (void)cursor.little32();  // Period.
    }
}

[[nodiscard]] inline bool ValidateP2193SyncWorldClocks(std::string_view body) {
    if (body.size() > kP2193BootstrapWorldBodyBudget) return false;
    PacketCursor cursor(body);
    switch (cursor.var32()) {
    case 0: {  // SyncState.
        const auto states = cursor.count(cursor.var32(), 3);
        for (std::uint32_t index = 0; index < states && cursor.valid(); ++index) {
            (void)cursor.var64();
            (void)cursor.signed32();
            (void)cursor.boolean();
        }
        break;
    }
    case 1: {  // InitializeRegistry.
        const auto clocks = cursor.count(cursor.var32(), 5);
        for (std::uint32_t index = 0; index < clocks && cursor.valid(); ++index) {
            (void)cursor.var64();
            cursor.string();
            (void)cursor.signed32();
            (void)cursor.boolean();
            ReadP2193TimeMarkers(cursor);
        }
        break;
    }
    case 2:  // AddTimeMarker.
        (void)cursor.var64();
        ReadP2193TimeMarkers(cursor);
        break;
    case 3: {  // RemoveTimeMarker.
        (void)cursor.var64();
        const auto markers = cursor.count(cursor.var32(), 1);
        for (std::uint32_t index = 0; index < markers && cursor.valid(); ++index) {
            (void)cursor.var64();
        }
        break;
    }
    default:
        return false;
    }
    return cursor.finished();
}

}  // namespace detail

// Only shared 2193/2225 body layouts can pass unchanged. The connection
// still owns player identity, loading screen IDs and resource pack progress.
[[nodiscard]] inline bool ValidateP2193BackendBootstrapEgressBody(
    std::uint32_t id, std::string_view body) {
    switch (id) {
    case 59: {  // SetCommandsEnabled.
        detail::PacketCursor cursor(body);
        (void)cursor.boolean();
        return cursor.finished();
    }
    case 60:  // SetDifficulty.
        return detail::ValidateP2193Difficulty(body);
    case 61:  // ChangeDimension.
        return detail::ValidateP2193ChangeDimension(body);
    case 82:  // ResourcePackDataInfo.
        return ReadResourcePackDataInfo(body).has_value();
    case 83:  // ResourcePackChunkData.
        return ReadResourcePackChunkData(body).has_value();
    case 115:  // NetworkStackLatency.
        return detail::ValidateP2193NetworkStackLatency(body);
    case 119:  // AvailableActorIdentifiers.
    case 165:  // SyncActorProperty.
    case 313: {  // JigsawStructureData.
        if (body.size() > detail::kP2193BootstrapNbtBodyBudget) return false;
        detail::PacketCursor cursor(body);
        return detail::ReadNetworkNbtCompound(cursor) && cursor.finished();
    }
    case 121:  // NetworkChunkPublisherUpdate.
        return detail::ValidateP2193NetworkChunkPublisherUpdate(body);
    case 124:  // LevelEventGeneric.
        return InspectP2225LegacyLevelEventGeneric(body) == LegacyLevelEventStatus::kValidated;
    case 187: {  // UpdateAbilities.
        if (body.size() > detail::kP2193BootstrapWorldBodyBudget) return false;
        detail::PacketCursor cursor(body);
        detail::ReadP2225AbilityData(cursor);
        return cursor.finished();
    }
    case 188: {  // UpdateAdventureSettings.
        detail::PacketCursor cursor(body);
        cursor.booleans(5);
        return cursor.finished();
    }
    case 337:  // VoxelShapes.
        return detail::ValidateP2193VoxelShapes(body);
    case 344:  // SyncWorldClocks.
        return detail::ValidateP2193SyncWorldClocks(body);
    default:
        return false;
    }
}

[[nodiscard]] inline bool ValidateP2193BackendBootstrapIngressBody(
    std::uint32_t id, std::string_view body) {
    detail::PacketCursor cursor(body);
    switch (id) {
    case 60:  // SetDifficulty; the native handler owns authorization.
        return detail::ValidateP2193Difficulty(body);
    case 84:  // ResourcePackChunkRequest.
        return ReadResourcePackChunkRequest(body).has_value();
    case 113:  // SetLocalPlayerAsInitialized.
        (void)cursor.var64();
        break;
    case 115:  // NetworkStackLatency.
        return detail::ValidateP2193NetworkStackLatency(body);
    case 312: {  // ServerboundLoadingScreen.
        const auto type = cursor.signed32();
        if (type < 0 || type > 2) return false;
        if (cursor.boolean()) (void)cursor.little32();
        break;
    }
    default:
        return false;
    }
    return cursor.finished();
}

}  // namespace magicstar::packet_adapters
