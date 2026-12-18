#pragma once

#include "MagicStar/PacketAdapters/Preview/PreviewWireModel.h"
#include "MagicStar/PacketAdapters/P2225/P2225Actor.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters::preview_passenger {

using preview_wire::BodyCheck;
using preview_wire::BodyDisposition;
using preview_wire::WireModel;

enum class PassengerPacket : unsigned { AddPlayer = 12, AddActor = 13, SetPassengerOfBlock = 357 };

struct PassengerLayout {
    std::size_t offset = 0;
    std::size_t end = 0;
    std::optional<std::uint8_t> pose;
    std::optional<std::uint64_t> block_type;
    std::array<char, 16> pack_uuid{};
    std::optional<std::int64_t> actor_unique_id;
};

[[nodiscard]] inline BodyCheck InspectBlockPassenger(
    std::string_view body, PassengerPacket packet, WireModel source, PassengerLayout& result) {
    if (body.size() > kP2225ActorDataBodyBudget)
        return {BodyDisposition::CapacityExceeded, "block passenger body exceeds the replay budget"};

    PassengerLayout layout;
    const auto read_passenger = [&](detail::StartGameCursor& cursor) {
        layout.offset = cursor.offset();
        const bool present = detail::ReadP2225PassengerOfBlock(cursor);
        if (present && cursor.valid()) {
            layout.pose = static_cast<std::uint8_t>(body[cursor.offset() - 1]);
            if (source == WireModel::P2259) {
                // Preserve the UUID byte order until a matching native writer is available.
                layout.block_type = cursor.little64();
                const auto wire_uuid = cursor.readBytes(layout.pack_uuid.size());
                std::copy(wire_uuid.begin(), wire_uuid.end(), layout.pack_uuid.begin());
            }
        }
        layout.end = cursor.offset();
        return present;
    };

    using Status = P2225ActorDataConversionStatus;
    detail::P2225ActorEnvelope actor;
    switch (packet) {
    case PassengerPacket::AddPlayer:
        if (detail::ReadAddPlayerEnvelope(body, actor, read_passenger) != Status::Converted)
            return {BodyDisposition::InvalidBody, "invalid AddPlayer envelope or device suffix"};
        break;
    case PassengerPacket::AddActor:
        if (detail::ReadAddActorEnvelope(body, actor, read_passenger) != Status::Converted)
            return {BodyDisposition::InvalidBody, "invalid AddActor envelope"};
        break;
    case PassengerPacket::SetPassengerOfBlock: {
        detail::StartGameCursor cursor(body);
        layout.actor_unique_id = cursor.signed64();
        read_passenger(cursor);
        if (!cursor.finished()) return {BodyDisposition::InvalidBody, "invalid SetPassengerOfBlock body"};
        break;
    }
    default:
        return {BodyDisposition::InvalidBody, "expected packet ID 12, 13 or 357"};
    }
    result = layout;
    return {};
}

[[nodiscard]] inline BodyCheck ProjectBlockPassenger(
    std::string_view body, PassengerPacket packet, WireModel source, WireModel target,
    std::string& output, PassengerLayout& result) {
    PassengerLayout parsed;
    const auto check = InspectBlockPassenger(body, packet, source, parsed);
    if (!check) return check;
    if (packet == PassengerPacket::AddPlayer && source == WireModel::P2225 &&
        target == WireModel::P2259 && parsed.pose) {
        // The server does not supply 2259's block identity and pack UUID.
        // Publish the player without the optional seat, keeping the device suffix.
        std::string player(body.substr(0, parsed.offset));
        player.push_back('\0');
        player.append(body.substr(parsed.end));
        output.swap(player);
        result = parsed;
        return {};
    }
    if (source != target && parsed.pose)
        return {BodyDisposition::CannotRepresent, "present passenger state requires verified block and pack identity"};
    output = std::string(body);
    result = parsed;
    return {};
}

} // namespace magicstar::packet_adapters::preview_passenger
