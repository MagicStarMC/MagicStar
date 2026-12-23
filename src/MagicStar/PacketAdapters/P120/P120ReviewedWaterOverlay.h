#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "MagicStar/PacketAdapters/Common/NetworkSubChunkView.h"

namespace magicstar::packet_adapters {
namespace detail {

// Native BDS 26.60.6 typed palette (Helix 8dbf6f6). These are block-state
// network hashes, not names, runtime family ordinals, or item IDs.
inline constexpr std::uint32_t kP2225ReviewedP120OverlayAir = 0xdbf44120U;
inline constexpr std::uint32_t kP2225ReviewedP120OverlaySourceWater = 0x483b8b2aU; // liquid_depth Int=0
inline constexpr std::uint32_t kP2225ReviewedP120OverlayDownBubble = 0xcc76d0e3U; // drag_down Byte=1
inline constexpr std::uint32_t kP2225ReviewedP120OverlayLichenFace4 = 0x2e7ee6d9U; // multi_face_direction_bits Int=4
inline constexpr std::uint32_t kP2225ReviewedP120OverlayLichenFace32 = 0x9517c79dU; // multi_face_direction_bits Int=32

} // namespace detail

struct P120ReviewedWaterOverlayTarget {
    std::uint32_t protocol;
    bool stateHashes;
    std::uint32_t air;
    std::uint32_t sourceWater;
    std::uint32_t downBubbleColumn;
    std::uint32_t glowLichenFace4;
    std::uint32_t glowLichenFace32;
};

namespace detail {

// Independently joined fixed BDS typed palettes (mc-zuri/bedrock-data
// f86a4c3, release 1.20.0.01/.11.01/.15.01/.30.02/.40.01/.50.03/.61.01)
// and each release's pinned Cloudburst palette. Both 594 builds agree.
// 618, 622 and 630 use the five same typed hashes, not neighbor ordinals.
inline constexpr auto MakeP120ReviewedHashedWaterOverlayTarget(std::uint32_t protocol) {
    return P120ReviewedWaterOverlayTarget{protocol, true,
        kP2225ReviewedP120OverlayAir, kP2225ReviewedP120OverlaySourceWater,
        kP2225ReviewedP120OverlayDownBubble, kP2225ReviewedP120OverlayLichenFace4,
        kP2225ReviewedP120OverlayLichenFace32};
}

inline constexpr std::array<P120ReviewedWaterOverlayTarget, 6> kP120ReviewedWaterOverlayTargets{{
    {589U, false, 11076U, 8671U, 8946U, 8791U, 8819U},
    {594U, false, 11064U, 8652U, 8927U, 8772U, 8800U},
    MakeP120ReviewedHashedWaterOverlayTarget(618U),
    MakeP120ReviewedHashedWaterOverlayTarget(622U),
    MakeP120ReviewedHashedWaterOverlayTarget(630U),
    {649U, false, 11889U, 9322U, 9597U, 9440U, 9468U},
}};

} // namespace detail

[[nodiscard]] constexpr const P120ReviewedWaterOverlayTarget* GetP120ReviewedWaterOverlayTarget(
    std::uint32_t protocol, bool targetStateHashes) {
    for (const auto& target : detail::kP120ReviewedWaterOverlayTargets)
        if (target.protocol == protocol && target.stateHashes == targetStateHashes) return &target;
    return nullptr;
}

[[nodiscard]] constexpr bool HasP120ReviewedWaterOverlay(
    std::uint32_t protocol, bool targetStateHashes) {
    return GetP120ReviewedWaterOverlayTarget(protocol, targetStateHashes) != nullptr;
}

// Standalone terrain predicate, not send authorization. The caller must prove
// the full native overworld #174 envelope, unique in-bounds offsets, entity
// EOF, and protected read-only eligibility. Confirm the strict mapper agrees
// with the target pins and strictly map EVERY original slot (including
// unreferenced primary slots). Keep both storages and packed indices; no air
// replacement or plant approximations in either wet layer.
[[nodiscard]] inline bool P120HasReviewedWaterOverlay(
    const NetworkSubChunkView& storage, std::uint32_t protocol, bool targetStateHashes) {
    using namespace detail;
    if (!HasP120ReviewedWaterOverlay(protocol, targetStateHashes)) return false;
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
