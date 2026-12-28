#pragma once

#include "MagicStar/Translation/Route.h"

namespace magicstar::translation {

Delivery playerControl(Route route, Frame frame, std::uint64_t player);
Delivery notification(Route route, Frame frame);
bool knownRequest(Route route, std::uint32_t id);

} // namespace magicstar::translation
