#pragma once

#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P2225/Data/P2225BlockProjectionData.h"
#include "MagicStar/PacketAdapters/Common/BlockProjection.h"

namespace magicstar::packet_adapters {

namespace detail {
inline constexpr BlockProjectionIndex kP2225BlockProjectionIndex{kP2225BlockProjectionRows};

[[nodiscard]] inline P2225BlockProjectionRow const* findP2225BlockProjectionRow(
    std::uint32_t source) {
  return FindBlockProjectionRow(kP2225BlockProjectionIndex, source);
}
}  // namespace detail

[[nodiscard]] inline bool matchesP2225BlockProjectionSource(
    std::uint32_t source, std::uint32_t rawHash) {
  auto row = detail::findP2225BlockProjectionRow(source);
  return row && row->sourceHash == rawHash;
}

// Candidate registry lookup only; a known source can still have no target
// representation.
[[nodiscard]] inline std::optional<std::uint32_t>
projectP2225BlockNetworkIdToP1001(std::uint32_t source) {
  return ProjectBlockNetworkId(detail::kP2225BlockProjectionIndex, source);
}

// Only world rendering uses aliases: they do not make the original item
// representable.
[[nodiscard]] inline std::optional<std::uint32_t>
projectP2225TerrainBlockToP1001(std::uint32_t source) {
  return ProjectTerrainBlock(detail::kP2225BlockProjectionIndex,
                             detail::kP2225TerrainAliasRows, source);
}

}  // namespace magicstar::packet_adapters
