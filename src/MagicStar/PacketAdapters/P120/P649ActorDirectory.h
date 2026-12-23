#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P649WorldDirectoriesData.h"
#include "MagicStar/PacketAdapters/P120/P662ActorDirectory.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP649AvailableActorIdentifiersPacketId = 119;
using P649ActorIdentity = P671ActorIdentity;

namespace detail {

[[nodiscard]] consteval std::uint64_t P649ActorBaseFingerprint() {
    std::uint64_t hash = 0xcbf29ce484222325ULL;
    const auto number = [&](std::uint32_t value) { hash = (hash ^ value) * 0x100000001b3ULL; };
    const auto text = [&](std::string_view value) {
        for (const auto byte : value) number(static_cast<unsigned char>(byte));
        number(0);
    };
    for (const auto& row : kP671ActorDirectoryRows) {
        if (row.name == kP662ExcludedP671Actor) continue;
        text(row.name);
        number(row.registry_id);
        text(row.base_identifier);
        number(row.has_spawn_egg);
        number(row.summonable);
    }
    return hash;
}

static_assert(P649ActorBaseFingerprint() == kP649ReviewedActorBaseFingerprint);
static_assert(kP662ActorDirectoryCount + kP649ActorAdditions.size() == kP649ActorDirectoryCount);

} // namespace detail

// Advertised static registry entry, not an actual actor ID or a spawn grant.
[[nodiscard]] constexpr const P649ActorIdentity* FindP649ActorIdentity(std::string_view name) noexcept {
    for (const auto& row : detail::kP649ActorAdditions) {
        if (row.identity.name == name) return &row.identity;
    }
    return FindP662ActorIdentity(name);
}

[[nodiscard]] inline std::string_view P649ActorDirectoryBody() {
    static const std::string directory = [] {
        std::string body("\x0a\0", 2);
        body.reserve(detail::kP649ActorDirectoryBodySize);
        const auto text = [&](std::string_view value) {
            wire::appendVarUInt32(body, static_cast<std::uint32_t>(value.size()));
            body.append(value);
        };
        const auto tag = [&](char type, std::string_view key) { body.push_back(type); text(key); };
        tag('\x09', "idlist");
        body.push_back('\x0a');
        wire::appendVarUInt32(body, static_cast<std::uint32_t>(detail::kP649ActorDirectoryCount) << 1);
        std::size_t index = 0;
        const auto add = [&](const P649ActorIdentity& row) {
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
            ++index;
        };
        auto extra = detail::kP649ActorAdditions.begin();
        const auto extra_end = detail::kP649ActorAdditions.end();
        const auto add_at_index = [&] {
            while (extra != extra_end && extra->index == index) add((extra++)->identity);
        };
        for (const auto& row : detail::kP671ActorDirectoryRows) {
            if (row.name == detail::kP662ExcludedP671Actor) continue;
            add_at_index();
            add(row);
        }
        add_at_index();
        body.push_back('\0');
        if (extra != extra_end || index != detail::kP649ActorDirectoryCount ||
            body.size() != detail::kP649ActorDirectoryBodySize) return std::string{};
        return body;
    }();
    return directory;
}

} // namespace magicstar::packet_adapters
