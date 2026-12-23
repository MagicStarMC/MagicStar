#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P120/Data/P671ActorDirectoryData.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP671AvailableActorIdentifiersPacketId = 119;

// Lookup an advertised actor type, not an entity instance or an actor spawn grant.
[[nodiscard]] constexpr const P671ActorIdentity* FindP671ActorIdentity(
    std::string_view name) noexcept {
    const auto& order = detail::kP671ActorDirectoryByName;
    const auto& rows = detail::kP671ActorDirectoryRows;
    const auto index = std::lower_bound(order.begin(), order.end(), name,
        [](auto row, auto key) { return rows[row].name < key; });
    return index != order.end() && rows[*index].name == name ? &rows[*index] : nullptr;
}

// The immutable stock 1.20.80 AvailableActorIdentifiers body. The caller owns
// framing and must select it only for a verified, vanilla 671 session.
[[nodiscard]] inline std::string_view P671ActorDirectoryBody() {
    static const std::string directory = [] {
        const auto& rows = detail::kP671ActorDirectoryRows;
        std::string body("\x0a\0", 2); // Unnamed root compound.
        body.reserve(detail::kP671ActorDirectoryBodySize);
        const auto text = [&body](std::string_view value) {
            wire::appendVarUInt32(body, static_cast<std::uint32_t>(value.size()));
            body.append(value);
        };
        const auto tag = [&body, &text](char type, std::string_view key) {
            body.push_back(type);
            text(key);
        };
        tag('\x09', "idlist");
        body.push_back('\x0a'); // List of compounds, followed by zigzag count.
        wire::appendVarUInt32(body, static_cast<std::uint32_t>(rows.size()) << 1);
        for (const auto& row : rows) {
            tag('\x08', "bid");
            text(row.base_identifier);
            tag('\x01', "hasspawnegg");
            body.push_back(static_cast<char>(row.has_spawn_egg));
            tag('\x08', "id");
            text(row.name);
            tag('\x03', "rid");
            wire::appendVarUInt32(body, row.registry_id << 1);
            tag('\x01', "summonable");
            body.push_back(static_cast<char>(row.summonable));
            body.push_back('\0');
        }
        body.push_back('\0');
        return body;
    }();
    return directory;
}

}  // namespace magicstar::packet_adapters
