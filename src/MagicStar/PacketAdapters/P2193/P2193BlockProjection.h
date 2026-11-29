#pragma once

#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P2193/Data/P2193BlockProjectionData.h"
#include "MagicStar/PacketAdapters/P2225/P2225BlockProjection.h"

namespace magicstar::packet_adapters {

namespace detail {
[[nodiscard]] inline std::optional<std::uint32_t>
ProjectP2193SameNameBlock(std::uint32_t source) {
  if (auto row = FindBlockProjectionRow(kP2193SameName, source)) {
    return row->target;
  }
  if (findP2225BlockProjectionRow(source)) {
    return source;
  }
  return std::nullopt;
}
}  // namespace detail

[[nodiscard]] inline std::optional<std::uint32_t>
ProjectP2225BlockNetworkIdToP2193(std::uint32_t source) {
  if (FindBlockProjectionRow(detail::kP2193TerrainAliases, source)) {
    return std::nullopt;
  }
  return detail::ProjectP2193SameNameBlock(source);
}

[[nodiscard]] inline std::optional<std::uint32_t>
ProjectP2225TerrainBlockToP2193(std::uint32_t source) {
  if (auto alias = FindBlockProjectionRow(detail::kP2193TerrainAliases, source)) {
    return alias->target;
  }
  return detail::ProjectP2193SameNameBlock(source);
}

}  // namespace magicstar::packet_adapters
