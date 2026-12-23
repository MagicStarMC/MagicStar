#pragma once

#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P120/P671ItemComponents.h"
#include "MagicStar/PacketAdapters/P120/P671Packets.h"

namespace magicstar::packet_adapters {

struct P671InitialWorldBodies {
    std::string startGame;
    std::string itemComponents;
    P975StartGameSourceMetadata source;
    std::string embeddedItems;
};

// Keep both outgoing definitions bound to the same exact 671 reference table.
// This is a body preparation step, not a session binding or admission grant.
[[nodiscard]] inline bool PrepareP671InitialWorld(
    std::string_view nativeStartGame, P975DefinitionSha256 sha256, P671InitialWorldBodies& output) {
    P671InitialWorldBodies converted;
    converted.embeddedItems = BuildP671BdsReferenceEmbeddedItemRegistry();
    if (ConvertP2225VanillaStartGameToP671(nativeStartGame, converted.startGame, converted.source,
                                          sha256, converted.embeddedItems) != StartGameConversionStatus::Converted ||
        !BuildP671BdsReferenceItemComponents(converted.embeddedItems, converted.itemComponents)) {
        return false;
    }
    output = std::move(converted);
    return true;
}

} // namespace magicstar::packet_adapters
