#pragma once

#include "MagicStar/Registries/ItemTable.h"
#include "MagicStar/PacketAdapters/Common/LegacyAimAssist.h"

namespace magicstar::translation {

Delivery bootstrap(Route route, Frame frame, const ItemTable* items);
Delivery animation(packet_adapters::ProtocolPair wire, Frame frame, std::uint64_t player);
Delivery aimPresets(Route route, Frame frame, const ItemTable& items,
                    const packet_adapters::LegacyAimCatalog* previous,
                    std::shared_ptr<const packet_adapters::LegacyAimCatalog>& published);

} // namespace magicstar::translation
