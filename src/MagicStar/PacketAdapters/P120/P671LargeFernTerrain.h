#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P120/P671OrdinaryGround.h"

namespace magicstar::packet_adapters {
namespace detail {

// Pinned BDS 26.60.6 and 1.20.80.05, with the literal 1.21.0.03
// transition. CC0 upgrade schema 0281 removes only double_plant_type;
// the upper_block_bit stays unchanged. See the adjacent terrain note.
struct P671LargeFernRow {
    std::uint32_t modernHash;
    std::uint32_t legacyHash;
};
inline constexpr std::array<P671LargeFernRow, 2> kP671LargeFernRows{{
    {0xb811f6d2U, 0xf8b175ccU}, // upper_block_bit=0
    {0xf6f8aa1dU, 0x37982917U}, // upper_block_bit=1
}};

} // namespace detail

// Only explicit legacy hash-mode egress on the reviewed native registry.
// Keep the previous four soils and identical-state map for every other ID.
[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP671WithLargeFern(
    std::uint32_t sourceId, P671OrdinaryGroundNetworkIds publishedMode) {
    if (publishedMode != P671OrdinaryGroundNetworkIds::StateHashes) return std::nullopt;
    for (const auto& row : detail::kP671LargeFernRows) {
        if (row.modernHash != sourceId) continue;
        const auto* native = FindBlockProjectionRow(detail::kP944BlockProjectionRows, sourceId);
        if (!native || native->sourceHash != row.modernHash || native->target != row.modernHash)
            return std::nullopt;
        return row.legacyHash;
    }
    return ProjectP2225TerrainToP671WithOrdinaryGround(sourceId, publishedMode);
}

} // namespace magicstar::packet_adapters
