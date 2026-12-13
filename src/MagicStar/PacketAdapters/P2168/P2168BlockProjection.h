#ifndef MAGICSTAR_PACKETADAPTERS_P2168_BLOCK_PROJECTION_H_
#define MAGICSTAR_PACKETADAPTERS_P2168_BLOCK_PROJECTION_H_

#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P2168/Data/P2168BlockProjectionData.h"
#include "MagicStar/PacketAdapters/Common/BlockProjection.h"

namespace magicstar::packet_adapters {

namespace detail {
inline constexpr BlockProjectionIndex kP2168BlockProjectionIndex{kP2168BlockProjectionRows};

[[nodiscard]] inline const P2168BlockProjectionRow* FindP2168BlockProjectionRow(
    std::uint32_t source_id) {
  return FindBlockProjectionRow(kP2168BlockProjectionIndex, source_id);
}
}  // namespace detail

[[nodiscard]] inline bool MatchesP2168BlockProjectionSource(
    std::uint32_t source_id, std::uint32_t raw_hash) {
  auto row = detail::FindP2168BlockProjectionRow(source_id);
  return row && row->sourceHash == raw_hash;
}

[[nodiscard]] inline std::optional<std::uint32_t>
ProjectP2225BlockNetworkIdToP2168(std::uint32_t source_id) {
  return ProjectBlockNetworkId(detail::kP2168BlockProjectionIndex, source_id);
}

[[nodiscard]] inline std::optional<std::uint32_t>
ProjectP2225TerrainBlockToP2168(std::uint32_t source_id) {
  return ProjectTerrainBlock(detail::kP2168BlockProjectionIndex,
                             detail::kP2168TerrainAliasRows, source_id);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKETADAPTERS_P2168_BLOCK_PROJECTION_H_
