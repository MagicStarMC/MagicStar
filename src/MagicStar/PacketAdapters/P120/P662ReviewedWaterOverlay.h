#pragma once

#include <cstddef>
#include <cstdint>

#include "MagicStar/PacketAdapters/P120/P120ReviewedWaterOverlay.h"

namespace magicstar::packet_adapters {
namespace detail {

// Independent .71.01 BDS/Cloudburst typed palette evidence: water depth 0
// (Int), drag-down 1 (Byte), and exact lichen masks 4 and 32 (Int).
inline constexpr P120ReviewedWaterOverlayTarget kP662ReviewedWaterOverlayTarget{
    662U, true, 0xdbf44120U, 0x483b8b2aU, 0xcc76d0e3U, 0x2e7ee6d9U, 0x9517c79dU,
};

} // namespace detail

[[nodiscard]] constexpr bool HasP662ReviewedWaterOverlay(bool targetStateHashes) {
    return targetStateHashes;
}

[[nodiscard]] constexpr const P120ReviewedWaterOverlayTarget* GetP662ReviewedWaterOverlayTarget(
    bool targetStateHashes) {
    return HasP662ReviewedWaterOverlay(targetStateHashes) ? &detail::kP662ReviewedWaterOverlayTarget : nullptr;
}

// The 662 caller must independently prove the complete entity-free #174 and
// apply strict typed identity to all palette slots. No historical dirt,
// plant, or air downgrade is allowed in either storage of a wet segment.
[[nodiscard]] inline bool P662HasReviewedWaterOverlay(
    const NetworkSubChunkView& storage, bool targetStateHashes) {
    using namespace detail;
    if (!HasP662ReviewedWaterOverlay(targetStateHashes)) return false;
    return storage.allTwoLayerBlocksMatch(
        [](std::size_t layer, std::uint32_t sourceId) {
            return layer == 0 || sourceId == kP2225ReviewedP120OverlayAir ||
                sourceId == kP2225ReviewedP120OverlaySourceWater;
        },
        [](std::uint32_t primary, std::uint32_t overlay) {
            if (overlay == kP2225ReviewedP120OverlayAir) return true;
            return overlay == kP2225ReviewedP120OverlaySourceWater &&
                (primary == kP2225ReviewedP120OverlayDownBubble ||
                    primary == kP2225ReviewedP120OverlayLichenFace4 ||
                    primary == kP2225ReviewedP120OverlayLichenFace32);
        });
}

} // namespace magicstar::packet_adapters
