#pragma once

#include "MagicStar/PacketAdapters/P120/P120Pre671StartGame.h"
#include "MagicStar/PacketAdapters/P120/P649ItemIdentity.h"
#include "MagicStar/PacketAdapters/P120/P649ResourcePacks.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP649StartGamePacketId = 11;
using P649StartGameBody = P120Pre671StartGameBody;

namespace detail {
struct P649VanillaStartGameProfile {
    static constexpr std::string_view baseGameVersion = kP649BaseGameVersion;
    [[nodiscard]] static std::string buildEmbeddedItems() {
        return BuildP649BdsReferenceEmbeddedItemRegistry();
    }
};
} // namespace detail

// 649 and 662 share this verified wire layout, never the item table or
// the target base version. This prepares #11 only; no 649 session is opened.
[[nodiscard]] inline StartGameConversionStatus ProjectP2225StartGameToP649(
    std::string_view nativeBody, P649StartGameBody& output, detail::P2225DefinitionSha256 sha256 = nullptr) {
    return detail::ProjectP2225Pre671StartGame<detail::P649VanillaStartGameProfile>(nativeBody, output, sha256);
}

// A separate target-only dialect. Use only with the exact corresponding
// ordinal bootstrap; the source remains the verified real hashed world.
[[nodiscard]] inline StartGameConversionStatus ProjectP2225OrdinalStartGameToP649(
    std::string_view nativeBody, P649StartGameBody& output, detail::P2225DefinitionSha256 sha256 = nullptr) {
    return detail::ProjectP2225Pre671StartGame<detail::P649VanillaStartGameProfile, false>(nativeBody, output, sha256);
}

} // namespace magicstar::packet_adapters
