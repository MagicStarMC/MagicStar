#pragma once

#include "MagicStar/Translation/Inventory.h"

namespace magicstar::translation {

Delivery actor(Route route, Frame packet, Exchange exchange);
Delivery actorDelta(Route route, std::string_view body);
Delivery playerAttributes(Route route, Frame frame);

} // namespace magicstar::translation
