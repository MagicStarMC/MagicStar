#pragma once

#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P120/P649ItemComponents.h"
#include "MagicStar/PacketAdapters/P120/P649StartGame.h"
#include "MagicStar/PacketAdapters/P120/P649Terrain.h"

namespace magicstar::packet_adapters {

struct P649InitialWorldBodies {
    P649StartGameBody startGame;
    std::string itemComponents;
    P649TerrainNetworkIds publishedTerrainMode = P649TerrainNetworkIds::StateHashes;
};

// Bind #162 to the exact 649 table emitted by this native #11 projection.
// Unsupported profiles must not leave a partial pair in the caller's output.
[[nodiscard]] inline StartGameConversionStatus PrepareP649InitialWorld(
    std::string_view nativeStartGame, P649InitialWorldBodies& output,
    detail::P2225DefinitionSha256 sha256 = nullptr,
    P649TerrainNetworkIds targetMode = P649TerrainNetworkIds::StateHashes) {
    using Mode = P649TerrainNetworkIds;
    if (targetMode != Mode::StateHashes && targetMode != Mode::PaletteOrdinals)
        return StartGameConversionStatus::UnsupportedWorld;
    P649InitialWorldBodies result;
    const auto status = targetMode == Mode::PaletteOrdinals
        ? ProjectP2225OrdinalStartGameToP649(nativeStartGame, result.startGame, sha256)
        : ProjectP2225StartGameToP649(nativeStartGame, result.startGame, sha256);
    if (status != StartGameConversionStatus::Converted) return status;
    result.publishedTerrainMode = result.startGame.publishedBlockIdsAreHashes
        ? Mode::StateHashes : Mode::PaletteOrdinals;
    if (result.publishedTerrainMode != targetMode) return StartGameConversionStatus::UnsupportedWorld;
    if (!BuildP649BdsReferenceItemComponents(result.startGame.embeddedItems, result.itemComponents)) {
        return StartGameConversionStatus::UnsupportedWorld;
    }
    output = std::move(result);
    return StartGameConversionStatus::Converted;
}

} // namespace magicstar::packet_adapters
