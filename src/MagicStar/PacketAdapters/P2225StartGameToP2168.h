#pragma once

#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/p2168_start_game.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline StartGameConversionStatus convertP2225StartGameToP2168(
    std::string_view body, std::string& output) {
  return ConvertP2225StartGameToP2168(body, output);
}

}  // namespace magicstar::packet_adapters
