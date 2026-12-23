#pragma once

#include <utility>

#include "MagicStar/PacketAdapters/P120/P120Pre671StartGame.h"
#include "MagicStar/PacketAdapters/P120/P630ItemComponents.h"
#include "MagicStar/PacketAdapters/P120/P630ResourcePacks.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP630StartGamePacketId = 11;

struct P630InitialWorldBodies {
    P120Pre671StartGameBody startGame;
    std::string itemComponents;
};

namespace detail {
struct P630VanillaStartGameProfile {
    static constexpr auto baseGameVersion = kP630BaseGameVersion;
    [[nodiscard]] static std::string buildEmbeddedItems() {
        return BuildP630BdsReferenceEmbeddedItemRegistry();
    }
};
} // namespace detail

// The 630 target retains verified state hashes. An exact .50.03 #162 must
// correspond to this #11's own, not a later release's, embedded item table.
[[nodiscard]] inline StartGameConversionStatus PrepareP630InitialWorld(
    std::string_view nativeStartGame, P630InitialWorldBodies& output,
    detail::P2225DefinitionSha256 sha256 = nullptr) {
    P630InitialWorldBodies result;
    const auto status = detail::ProjectP2225Pre671StartGame<detail::P630VanillaStartGameProfile>(
        nativeStartGame, result.startGame, sha256);
    if (status != StartGameConversionStatus::Converted) return status;
    if (!result.startGame.publishedBlockIdsAreHashes ||
        !BuildP630BdsReferenceItemComponents(result.startGame.embeddedItems, result.itemComponents))
        return StartGameConversionStatus::UnsupportedWorld;
    output = std::move(result);
    return StartGameConversionStatus::Converted;
}

} // namespace magicstar::packet_adapters
