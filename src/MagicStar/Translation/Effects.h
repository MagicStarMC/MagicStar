#pragma once

#include "MagicStar/Translation/Inventory.h"

namespace magicstar::translation {

Delivery levelSound(Route route, Frame frame, PacketDirection direction, const BlockMap& blocks);
Delivery effect(Route route, Frame frame, Exchange exchange);

} // namespace magicstar::translation
