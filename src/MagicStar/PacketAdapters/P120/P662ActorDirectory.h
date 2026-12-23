#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P662ActorDirectoryData.h"
#include "MagicStar/PacketAdapters/P120/P671ActorDirectory.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP662AvailableActorIdentifiersPacketId = 119;
using P662ActorIdentity = P671ActorIdentity;

namespace detail {

[[nodiscard]] consteval std::uint64_t P662ActorParentFingerprint() {
    std::uint64_t hash = 0xcbf29ce484222325ULL;
    const auto push = [&](std::uint32_t v) { hash = (hash ^ v) * 0x100000001b3ULL; };
    const auto text = [&](std::string_view value) {
        for (const auto c : value) push(static_cast<unsigned char>(c));
        push(0);
    };
    for (const auto& row : kP671ActorDirectoryRows) {
        text(row.name);
        push(row.registry_id);
        text(row.base_identifier);
        push(row.has_spawn_egg);
        push(row.summonable);
    }
    return hash;
}

static_assert(P662ActorParentFingerprint() == kP662ReviewedParentActorFingerprint);
static_assert(kP671ActorDirectoryRows.size() == 1 + kP662ActorDirectoryCount);
static_assert(FindP671ActorIdentity(kP662ExcludedP671Actor)->registry_id == 142);

} // namespace detail

// Directory identity only, not a runtime actor ID or permission to spawn it.
[[nodiscard]] constexpr const P662ActorIdentity* FindP662ActorIdentity(std::string_view name) noexcept {
    return name == detail::kP662ExcludedP671Actor ? nullptr : FindP671ActorIdentity(name);
}

// A separately proved, ordered 662 subset, not passthrough of the 671 body.
[[nodiscard]] inline std::string_view P662ActorDirectoryBody() {
    static const std::string body = [] {
        std::string encoded("\x0a\0", 2);
        encoded.reserve(detail::kP662ActorDirectoryBodySize);
        const auto text = [&encoded](std::string_view value) {
            wire::appendVarUInt32(encoded, static_cast<std::uint32_t>(value.size()));
            encoded.append(value);
        };
        const auto tag = [&](char type, std::string_view key) {
            encoded.push_back(type);
            text(key);
        };
        tag('\x09', "idlist");
        encoded.push_back('\x0a');
        wire::appendVarUInt32(encoded, static_cast<std::uint32_t>(detail::kP662ActorDirectoryCount) << 1);
        for (const auto& row : detail::kP671ActorDirectoryRows) {
            if (row.name == detail::kP662ExcludedP671Actor) continue;
            tag('\x08', "bid");
            text(row.base_identifier);
            tag('\x01', "hasspawnegg");
            encoded.push_back(static_cast<char>(row.has_spawn_egg));
            tag('\x08', "id");
            text(row.name);
            tag('\x03', "rid");
            wire::appendVarUInt32(encoded, row.registry_id << 1);
            tag('\x01', "summonable");
            encoded.push_back(static_cast<char>(row.summonable));
            encoded.push_back('\0');
        }
        encoded.push_back('\0');
        if (encoded.size() != detail::kP662ActorDirectoryBodySize) return std::string{};
        return encoded;
    }();
    return body;
}

} // namespace magicstar::packet_adapters
