#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P2193BlockProjectionToP2225Data.h"
#include "MagicStar/PacketAdapters/P2225BlockProjection.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline std::optional<std::uint32_t>
ProjectP2193ExactBlockNetworkIdToP2225(std::uint32_t source) {
  const auto& exclusions = detail::kP2193ToP2225ExactExclusions;
  if (detail::findP2225BlockProjectionRow(source) &&
      !std::binary_search(exclusions.begin(), exclusions.end(), source)) {
    return source;
  }
  return std::nullopt;
}

// A neutral connection shape is only a terrain display binding.
[[nodiscard]] inline std::optional<std::uint32_t>
ProjectP2193TerrainBlockToP2225(std::uint32_t source) {
  if (const auto row = FindBlockProjectionRow(detail::kP2193ToP2225TerrainRows, source)) {
    return row->target;
  }
  return ProjectP2193ExactBlockNetworkIdToP2225(source);
}

}  // namespace magicstar::packet_adapters
