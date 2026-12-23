#pragma once

#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P120/P662ItemComponents.h"
#include "MagicStar/PacketAdapters/P120/P662StartGame.h"

namespace magicstar::packet_adapters {

struct P662InitialWorldBodies {
    P662StartGameBody startGame;
    std::string itemComponents;
};

// Prepare both legacy bodies atomically from one native StartGame and its
// exact embedded registry. No session is selected or advanced here.
[[nodiscard]] inline StartGameConversionStatus PrepareP662InitialWorld(
    std::string_view nativeStartGame, P662InitialWorldBodies& output,
    detail::P2225DefinitionSha256 sha256 = nullptr) {
    P662InitialWorldBodies result;
    const auto status = ProjectP2225StartGameToP662(nativeStartGame, result.startGame, sha256);
    if (status != StartGameConversionStatus::Converted) return status;
    if (!BuildP662BdsReferenceItemComponents(result.startGame.embeddedItems, result.itemComponents)) {
        return StartGameConversionStatus::UnsupportedWorld;
    }
    output = std::move(result);
    return StartGameConversionStatus::Converted;
}

} // namespace magicstar::packet_adapters
