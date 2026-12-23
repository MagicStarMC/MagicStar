#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P618BootstrapProofData.h"
#include "MagicStar/PacketAdapters/P120/P622ItemComponents.h"
#include "MagicStar/PacketAdapters/P120/P622WorldDirectories.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP618AvailableActorIdentifiersPacketId = 119;
inline constexpr std::uint32_t kP618BiomeDefinitionListPacketId = 122;
inline constexpr std::uint32_t kP618ItemComponentPacketId = 162;
using P618ItemIdentity = P622ItemIdentity;
using P618ActorIdentity = P622ActorIdentity;

namespace detail {

// The pinned 618 sources were independently reproduced before sharing these
// encoders. The fingerprint guards locally produced bytes, not untrusted data.
[[nodiscard]] inline bool MatchesP618BootstrapProof(
    std::string_view body, std::size_t size, std::uint64_t fingerprint) noexcept {
    return body.size() == size && P630DirectoryFingerprint(body) == fingerprint;
}

[[nodiscard]] inline const std::string& P618ItemTable() {
    static const std::string checked = [] {
        auto field = BuildP622BdsReferenceEmbeddedItemRegistry();
        if (!MatchesP618BootstrapProof(field, kP618ItemFieldBodySize, kP618ItemFieldWireFingerprint))
            return std::string{};
        return field;
    }();
    return checked;
}

} // namespace detail

[[nodiscard]] constexpr const P618ItemIdentity* FindP618ItemIdentity(std::string_view name) noexcept {
    return FindP622ItemIdentity(name);
}

[[nodiscard]] constexpr const P618ItemIdentity* FindP618ItemIdentity(std::int32_t itemId) noexcept {
    return FindP622ItemIdentity(itemId);
}

[[nodiscard]] inline std::string BuildP618BdsReferenceEmbeddedItemRegistry() {
    return detail::P618ItemTable(); // Empty indicates the shared encoder drifted.
}

[[nodiscard]] inline bool BuildP618BdsReferenceItemComponents(
    std::string_view embeddedItems, std::string& output) {
    const auto& items = detail::P618ItemTable();
    if (items.empty() || embeddedItems != items) return false;
    std::string body;
    if (!BuildP622BdsReferenceItemComponents(items, body) ||
        !detail::MatchesP618BootstrapProof(body, detail::kP618ComponentsBodySize, detail::kP618ComponentsWireFingerprint))
        return false;
    output.swap(body);
    return true;
}

[[nodiscard]] constexpr const P618ActorIdentity* FindP618ActorIdentity(std::string_view name) noexcept {
    return FindP622ActorIdentity(name);
}

[[nodiscard]] constexpr std::optional<std::uint16_t> FindP618BiomeId(std::string_view name) noexcept {
    return FindP622BiomeId(name);
}

[[nodiscard]] inline std::string_view P618ActorDirectoryBody() {
    static const auto checked = [] {
        const auto body = P622ActorDirectoryBody();
        return detail::MatchesP618BootstrapProof(body, detail::kP618ActorBodySize, detail::kP618ActorWireFingerprint)
            ? body : std::string_view{};
    }();
    return checked;
}

[[nodiscard]] inline std::string_view P618BiomeDefinitionBody() {
    static const auto checked = [] {
        const auto body = P622BiomeDefinitionBody();
        return detail::MatchesP618BootstrapProof(body, detail::kP618BiomeBodySize, detail::kP618BiomeWireFingerprint)
            ? body : std::string_view{};
    }();
    return checked;
}

} // namespace magicstar::packet_adapters
