#ifndef MAGICSTAR_PACKETADAPTERS_P975_BLOCK_PROJECTION_H_
#define MAGICSTAR_PACKETADAPTERS_P975_BLOCK_PROJECTION_H_

#include "MagicStar/PacketAdapters/P975/Data/P975BlockProjectionData.h"
#include "MagicStar/PacketAdapters/Common/BlockProjection.h"

namespace magicstar::packet_adapters {
namespace detail {
inline constexpr BlockProjectionIndex kP975BlockProjectionIndex{kP975BlockProjectionRows};

[[nodiscard]] inline const P975BlockProjectionRow* FindP975BlockProjectionRow(
    std::uint32_t source_id) {
  return FindBlockProjectionRow(kP975BlockProjectionIndex, source_id);
}
}  // namespace detail

[[nodiscard]] inline bool MatchesP975BlockProjectionSource(
    std::uint32_t source_id, std::uint32_t raw_hash) {
  auto row = detail::FindP975BlockProjectionRow(source_id);
  return row && row->sourceHash == raw_hash;
}

[[nodiscard]] inline std::optional<std::uint32_t>
ProjectP2225BlockNetworkIdToP975(std::uint32_t source_id) {
  return ProjectBlockNetworkId(detail::kP975BlockProjectionIndex, source_id);
}

[[nodiscard]] inline std::optional<std::uint32_t>
ProjectP2225TerrainBlockToP975(std::uint32_t source_id) {
  return ProjectTerrainBlock(detail::kP975BlockProjectionIndex,
                             detail::kP975TerrainAliasRows, source_id);
}
}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKETADAPTERS_P975_BLOCK_PROJECTION_H_
