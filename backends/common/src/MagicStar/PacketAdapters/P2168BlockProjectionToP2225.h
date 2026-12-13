#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/BlockProjection.h"
#include "MagicStar/PacketAdapters/P2168BlockProjectionToP2225Data.h"
#include "MagicStar/PacketAdapters/P2225BlockProjection.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline std::optional<std::uint32_t>
ProjectP2168ExactBlockNetworkIdToP2225(std::uint32_t source_id) {
  const auto& exclusions = detail::kP2168ToP2225ExactExclusions;
  if (detail::findP2225BlockProjectionRow(source_id) &&
      !std::binary_search(exclusions.begin(), exclusions.end(), source_id)) {
    return source_id;
  }
  return std::nullopt;
}

// Added connection and corner values are suitable only for outbound display.
[[nodiscard]] inline std::optional<std::uint32_t>
ProjectP2168TerrainBlockToP2225(std::uint32_t source_id) {
  if (const auto* row = FindBlockProjectionRow(detail::kP2168ToP2225TerrainRows, source_id)) {
    return row->target;
  }
  return ProjectP2168ExactBlockNetworkIdToP2225(source_id);
}

}  // namespace magicstar::packet_adapters
