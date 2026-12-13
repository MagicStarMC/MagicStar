#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2168ActorMetadata.h"
#include "MagicStar/PacketAdapters/P2225PlayerMovementCodec.h"

namespace magicstar::packet_adapters {
namespace detail {

[[nodiscard]] inline P2225ActorDataConversionStatus ValidateP2168SetActorData(
    std::string_view body) {
    using Status = P2225ActorDataConversionStatus;
    if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;

    StartGameCursor cursor(body);
    (void)cursor.var64(); // Actor runtime ID.
    const auto status = ReadP2168ActorMetadataForP2225(cursor);
    if (status != Status::Converted) return status;
    ReadP2225ActorProperties(cursor);
    (void)cursor.var64(); // Tick.
    return cursor.finished() ? Status::Converted : Status::Malformed;
}

[[nodiscard]] inline P2225ActorDataConversionStatus ValidateP2168MovePlayer(std::string_view body) {
    using Status = P2225ActorDataConversionStatus;
    movement_detail::MovePlayerView movement;
    switch (movement_detail::ParseMovePlayer(body, movement)) {
    case PlayerMovementConversionStatus::Malformed: return Status::Malformed;
    case PlayerMovementConversionStatus::TooLarge: return Status::TooLarge;
    case PlayerMovementConversionStatus::Unsupported: return Status::Unsupported;
    case PlayerMovementConversionStatus::Converted: break;
    }
    if (!movement.has_teleport) return Status::Converted;

    // Native command teleports use ActorType::Undefined in both protocols.
    constexpr std::uint8_t teleportMode = 2;
    constexpr std::uint32_t commandCause = 3;
    constexpr std::uint32_t undefinedActorType = 1;
    const auto teleport = body.substr(movement.presence_offset + 1, 8);
    const auto cause = wire::little32(teleport.substr(0, 4));
    const auto sourceActorType = wire::little32(teleport.substr(4));
    return movement.mode == teleportMode && cause == commandCause && sourceActorType == undefinedActorType
        ? Status::Converted : Status::Unsupported;
}

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2168MoveActorAbsolute(
    std::string_view body, std::string& output) {
    using Status = P2225ActorDataConversionStatus;
    if (body.size() > kPlayerMovementByteBudget) return Status::TooLarge;

    movement_detail::MovementCursor cursor(body);
    if (!cursor.Var64()) return Status::Malformed;
    const auto flags = cursor.Byte();
    if (!flags || !cursor.Float() || !cursor.Float() || !cursor.Float() ||
        !cursor.Skip(3) || !cursor.Finished()) {
        return Status::Malformed;
    }
    if ((*flags & 0xf0U) != 0) return Status::Unsupported;

    // Both native writers use the same body, including only three rotation bytes.
    std::string target(body);
    output.swap(target);
    return Status::Converted;
}

} // namespace detail

// Converted authorizes passthrough of the complete source body.
[[nodiscard]] inline P2225ActorDataConversionStatus ValidateP2168ActorUpdateForP2225(
    std::uint32_t packetId, std::string_view body) {
    using Status = P2225ActorDataConversionStatus;
    switch (packetId) {
    case 14: // RemoveActor carries one signed actor ID.
    case 17: { // TakeItemActor carries two unsigned runtime IDs.
        const unsigned id_count = packetId == 14 ? 1 : 2;
        if (body.size() > 10 * id_count) return Status::TooLarge;
        movement_detail::MovementCursor cursor(body);
        for (unsigned index = 0; index < id_count; ++index) {
            if (!cursor.Var64()) return Status::Malformed;
        }
        return cursor.Finished() ? Status::Converted : Status::Malformed;
    }
    case 19: return detail::ValidateP2168MovePlayer(body);
    case 39: return detail::ValidateP2168SetActorData(body);
    default: return Status::Unsupported;
    }
}

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2168ActorUpdateToP2225(
    std::uint32_t packetId, std::string_view body, std::string& output) {
    using Status = P2225ActorDataConversionStatus;
    if (packetId == 18) return detail::ConvertP2168MoveActorAbsolute(body, output);
    if (packetId != 111) return Status::Unsupported; // MoveActorDelta.
    if (body.size() >= kPlayerMovementByteBudget) return Status::TooLarge;

    // 2168 supplies no interpolation duration. Preserve all movement flags and
    // use the 2225 duration of zero ticks without inventing a timing interval.
    std::string target(body);
    target.push_back('\0');
    movement_detail::MoveActorDeltaView parsed;
    if (movement_detail::ParseMoveActorDelta(target, parsed) !=
            PlayerMovementConversionStatus::Converted ||
        parsed.ticks_offset != body.size()) {
        return Status::Malformed;
    }
    output.swap(target);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
