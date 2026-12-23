#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P120/P120ReviewedOverlayDryGround.h"
#include "MagicStar/PacketAdapters/P120/P662ReviewedWaterOverlay.h"

namespace magicstar::packet_adapters {

class P662ReviewedOverlayDryDirtProof {
public:
    // Valid only for the exact storage from which this proof was built.
    [[nodiscard]] constexpr std::optional<std::uint32_t> project(std::uint32_t sourceHash) const {
        if (mReferenced && sourceHash == kSourceDirt) return 0x680b9126U;
        return std::nullopt;
    }

private:
    // Native 26.60.6 dirt{}; old .71.01 BDS and Cloudburst independently
    // pin dirt{dirt_type:TAG_String="normal"} to 0x680b9126. This is not coarse dirt.
    static constexpr std::uint32_t kSourceDirt = 0x824eef86U;

    explicit constexpr P662ReviewedOverlayDryDirtProof(bool referenced)
        : mReferenced(referenced) {}

    friend std::optional<P662ReviewedOverlayDryDirtProof> VerifyP2225P662ReviewedOverlayDryDirt(
        const NetworkSubChunkView&, bool, P120ReviewedOverlayDryGroundContext);

    bool mReferenced;
};

// Never applies to dry, single-storage packets, unrelated protocols, or
// the overlay itself. Two original palettes and their full 4,096-index
// pairing are already structurally validated by NetworkSubChunkView. The
// caller still proves the native reply/empty tail and maps all other slots
// by 662 identity; this proof adds only one historical primary state.
[[nodiscard]] inline std::optional<P662ReviewedOverlayDryDirtProof> VerifyP2225P662ReviewedOverlayDryDirt(
    const NetworkSubChunkView& storage, bool targetStateHashes, P120ReviewedOverlayDryGroundContext context) {
    using namespace detail;
    if (!HasP662ReviewedWaterOverlay(targetStateHashes) || context.dimension != 0 ||
        !context.verifiedNativeSource || !context.verifiedNoBlockEntities)
        return std::nullopt;

    constexpr auto dirt = P662ReviewedOverlayDryDirtProof::kSourceDirt;
    bool declared = false;
    bool referenced = false;
    if (!storage.allTwoLayerBlocksMatch(
        [&](std::size_t layer, std::uint32_t sourceHash) {
            if (layer == 1) return sourceHash == kP2225ReviewedP120OverlayAir ||
                sourceHash == kP2225ReviewedP120OverlaySourceWater;
            if (sourceHash != dirt) return true;
            if (declared) return false;
            declared = true;
            return true;
        },
        [&](std::uint32_t primary, std::uint32_t overlay) {
            if (primary == dirt) {
                if (overlay != kP2225ReviewedP120OverlayAir) return false;
                referenced = true;
                return true;
            }
            if (context.reviewedPlantWater && context.reviewedPlantWater->permitsReviewedWaterPair(storage, primary, overlay))
                return true;
            return overlay == kP2225ReviewedP120OverlayAir ||
                (overlay == kP2225ReviewedP120OverlaySourceWater &&
                    (primary == kP2225ReviewedP120OverlayDownBubble ||
                     primary == kP2225ReviewedP120OverlayLichenFace4 ||
                     primary == kP2225ReviewedP120OverlayLichenFace32));
        }) || declared != referenced)
        return std::nullopt;
    return P662ReviewedOverlayDryDirtProof(referenced);
}

} // namespace magicstar::packet_adapters
