#pragma once

#include "MagicStar/PacketAdapters/P120/P120Pre671StartGame.h"
#include "MagicStar/PacketAdapters/P120/P662ItemIdentity.h"
#include "MagicStar/PacketAdapters/P120/P662ResourcePacks.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP662StartGamePacketId = 11;
using P662StartGameBody = P120Pre671StartGameBody;

namespace detail {
struct P662VanillaStartGameProfile {
    static constexpr std::string_view baseGameVersion = kP662BaseGameVersion;
    [[nodiscard]] static std::string buildEmbeddedItems() {
        return BuildP662BdsReferenceEmbeddedItemRegistry();
    }
};
} // namespace detail

// Offline body only. A sender still needs the 662 ItemComponent, native
// pack/world milestones, and actual server-generated terrain.
[[nodiscard]] inline StartGameConversionStatus ProjectP2225StartGameToP662(
    std::string_view nativeBody, P662StartGameBody& output, detail::P2225DefinitionSha256 sha256 = nullptr) {
    return detail::ProjectP2225Pre671StartGame<detail::P662VanillaStartGameProfile>(nativeBody, output, sha256);
}

} // namespace magicstar::packet_adapters
