#pragma once

#include <utility>

#include "MagicStar/PacketAdapters/P120/P120Pre671StartGame.h"
#include "MagicStar/PacketAdapters/P120/P618BootstrapData.h"
#include "MagicStar/PacketAdapters/P120/P618ResourcePacks.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP618StartGamePacketId = 11;

struct P618InitialWorldBodies {
    P120Pre671StartGameBody startGame;
    std::string itemComponents;
};

namespace detail {
struct P618VanillaStartGameProfile {
    static constexpr auto baseGameVersion = kP618BaseGameVersion;
    [[nodiscard]] static std::string buildEmbeddedItems() {
        return BuildP618BdsReferenceEmbeddedItemRegistry();
    }
};
} // namespace detail

// 618's Go and locked PocketMine writers were compared independently.
// This profile selects its own pinned .30.02 item and component proof and
// never treats another protocol's negotiation state as 618 readiness.
[[nodiscard]] inline StartGameConversionStatus PrepareP618InitialWorld(
    std::string_view nativeStartGame, P618InitialWorldBodies& output,
    detail::P2225DefinitionSha256 sha256 = nullptr) {
    P618InitialWorldBodies result;
    const auto status = detail::ProjectP2225Pre671StartGame<detail::P618VanillaStartGameProfile>(
        nativeStartGame, result.startGame, sha256);
    if (status != StartGameConversionStatus::Converted) return status;
    if (!result.startGame.publishedBlockIdsAreHashes ||
        !BuildP618BdsReferenceItemComponents(result.startGame.embeddedItems, result.itemComponents))
        return StartGameConversionStatus::UnsupportedWorld;
    output = std::move(result);
    return StartGameConversionStatus::Converted;
}

} // namespace magicstar::packet_adapters
