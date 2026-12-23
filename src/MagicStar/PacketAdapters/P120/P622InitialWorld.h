#pragma once

#include <utility>

#include "MagicStar/PacketAdapters/P120/P120Pre671StartGame.h"
#include "MagicStar/PacketAdapters/P120/P622ItemComponents.h"
#include "MagicStar/PacketAdapters/P120/P622ResourcePacks.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP622StartGamePacketId = 11;
using P622StartGameBody = P120Pre671StartGameBody;

struct P622InitialWorldBodies {
    P622StartGameBody startGame;
    std::string itemComponents;
};

namespace detail {
struct P622VanillaStartGameProfile {
    static constexpr auto baseGameVersion = kP622BaseGameVersion;
    [[nodiscard]] static std::string buildEmbeddedItems() {
        return BuildP622BdsReferenceEmbeddedItemRegistry();
    }
};
} // namespace detail

// gophertunnel a3633787 and PocketMine's 69c36c96 confirm the shape.
// This body uses only the independently pinned 1.20.40.01 table.
[[nodiscard]] inline StartGameConversionStatus ProjectP2225StartGameToP622(
    std::string_view nativeStartGame, P622StartGameBody& output,
    detail::P2225DefinitionSha256 sha256 = nullptr) {
    return detail::ProjectP2225Pre671StartGame<detail::P622VanillaStartGameProfile>(
        nativeStartGame, output, sha256);
}

// Build the only companion #162 for that table. No later family's items,
// generation flag, peer, or admission state can enter this projection.
[[nodiscard]] inline StartGameConversionStatus PrepareP622InitialWorld(
    std::string_view nativeStartGame, P622InitialWorldBodies& output,
    detail::P2225DefinitionSha256 sha256 = nullptr) {
    P622InitialWorldBodies result;
    const auto status = ProjectP2225StartGameToP622(nativeStartGame, result.startGame, sha256);
    if (status != StartGameConversionStatus::Converted) return status;
    if (!BuildP622BdsReferenceItemComponents(result.startGame.embeddedItems, result.itemComponents))
        return StartGameConversionStatus::UnsupportedWorld;
    output = std::move(result);
    return StartGameConversionStatus::Converted;
}

} // namespace magicstar::packet_adapters
