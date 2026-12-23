#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P630WorldDirectoriesData.h"
#include "MagicStar/PacketAdapters/P120/P649BiomeDefinitions.h"
#include "MagicStar/PacketAdapters/P120/P662ActorDirectory.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP630AvailableActorIdentifiersPacketId = 119;
inline constexpr std::uint32_t kP630BiomeDefinitionListPacketId = 122;
using P630ActorIdentity = P671ActorIdentity;

namespace detail {

// Snapshot guard for base encoder drift, not a security or wire checksum.
[[nodiscard]] constexpr std::uint64_t P630DirectoryFingerprint(std::string_view body) {
    std::uint64_t fingerprint = 0xcbf29ce484222325ULL;
    for (const auto byte : body)
        fingerprint = (fingerprint ^ static_cast<unsigned char>(byte)) * 0x100000001b3ULL;
    return fingerprint;
}

} // namespace detail

[[nodiscard]] constexpr const P630ActorIdentity* FindP630ActorIdentity(std::string_view name) noexcept {
    return FindP662ActorIdentity(name); // Same proven typed identities; wire order is not the same.
}

[[nodiscard]] inline std::string_view P630ActorDirectoryBody() {
    static const std::string directory = [] {
        const auto source = P662ActorDirectoryBody();
        if (source.size() != detail::kP630ActorDirectoryBodySize ||
            detail::P630DirectoryFingerprint(source) != detail::kP630ActorBaseWireFingerprint)
            return std::string{};
        std::string result;
        result.reserve(source.size());
        result.append(source.substr(0, detail::kP630ActorPermutationStart));
        for (const auto& span : detail::kP630ActorWireOrder)
            result.append(source.substr(span.offset, span.size));
        result.append(source.substr(detail::kP630ActorPermutationEnd));
        if (result.size() != source.size()) return std::string{};
        return result;
    }();
    return directory;
}

[[nodiscard]] constexpr std::optional<std::uint16_t> FindP630BiomeId(std::string_view name) noexcept {
    return FindP649BiomeId(name);
}

// The pinned PocketMine server-generated 630 body is exactly the same bytes
// as the 649 profile. The identity is verified separately against 630 BDS.
[[nodiscard]] inline std::string_view P630BiomeDefinitionBody() {
    static const auto verified = [] {
        const auto body = P649BiomeDefinitionBody();
        if (body.size() != detail::kP630BiomeBodySize ||
            detail::P630DirectoryFingerprint(body) != detail::kP630BiomeWireFingerprint)
            return std::string_view{};
        return body;
    }();
    return verified;
}

} // namespace magicstar::packet_adapters
