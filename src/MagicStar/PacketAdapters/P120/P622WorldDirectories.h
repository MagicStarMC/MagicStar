#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P622WorldDirectoriesData.h"
#include "MagicStar/PacketAdapters/P120/P630WorldDirectories.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP622AvailableActorIdentifiersPacketId = 119;
inline constexpr std::uint32_t kP622BiomeDefinitionListPacketId = 122;
using P622ActorIdentity = P630ActorIdentity;

[[nodiscard]] constexpr const P622ActorIdentity* FindP622ActorIdentity(std::string_view name) noexcept {
    return FindP630ActorIdentity(name); // All 122 typed identities independently proven equal.
}

[[nodiscard]] constexpr std::optional<std::uint16_t> FindP622BiomeId(std::string_view name) noexcept {
    return FindP630BiomeId(name); // The independent 622 numeric biome palette agrees.
}

// Both version-specific profiles were independently checked before reusing
// the established encoders. An encoder change must not leak into this version.
[[nodiscard]] inline std::string_view P622ActorDirectoryBody() {
    static const auto checked = [] {
        const auto reference = P630ActorDirectoryBody();
        if (reference.size() != detail::kP622ActorDirectoryBodySize ||
            detail::P630DirectoryFingerprint(reference) != detail::kP622ActorDirectoryWireFingerprint)
            return std::string_view{};
        return reference;
    }();
    return checked;
}

[[nodiscard]] inline std::string_view P622BiomeDefinitionBody() {
    static const auto checked = [] {
        const auto reference = P630BiomeDefinitionBody();
        if (reference.size() != detail::kP622BiomeBodySize ||
            detail::P630DirectoryFingerprint(reference) != detail::kP622BiomeWireFingerprint)
            return std::string_view{};
        return reference;
    }();
    return checked;
}

} // namespace magicstar::packet_adapters
