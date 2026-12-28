#pragma once

#include "MagicStar/Translation/Route.h"

#include <vector>

namespace magicstar::translation {

Delivery roster(Route route, std::string_view body, std::vector<std::string>& before);

} // namespace magicstar::translation
