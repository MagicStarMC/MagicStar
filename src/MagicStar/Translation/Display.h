#pragma once

#include "MagicStar/Translation/Route.h"
#include <vector>

namespace magicstar::translation {

Delivery scoreboard(Route route, Frame frame, std::vector<std::string>& before);
Delivery mapUpdate(Route route, std::string_view body);
Delivery bossNotice(Route route, std::string_view body);
Delivery bossRequest(Route route, std::string_view body, std::int64_t player);

} // namespace magicstar::translation
