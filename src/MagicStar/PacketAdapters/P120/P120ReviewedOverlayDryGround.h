#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P120/P120ReviewedWaterOverlay.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedWetPlantDelivery.h"

namespace magicstar::packet_adapters {

struct P120ReviewedOverlayDryGroundContext {
    std::int32_t dimension{-1};
    bool verifiedNativeSource{};
    bool verifiedNoBlockEntities{};
    // Optional complete wet-plant proof for this same immutable storage.
    // Historical ground beneath any water remains forbidden.
    const detail::P120WetPlantOverlayProof* reviewedPlantWater = nullptr;
};

namespace detail {

// Modern, propertyless block-state hashes. The old stone_type and dirt_type
// strings are exact historical states; soil outside these rows stays strict.
inline constexpr std::array<std::uint32_t, 5> kP120DryGroundSourceHashes{{
    0x64510a10U, 0x80310e21U, 0x824eef86U, 0x974e182aU, 0xc9c734f6U,
}};

struct P120DryGroundTarget {
    std::uint32_t protocol;
    bool stateHashes;
    unsigned enabledRows;
    std::array<std::uint32_t, kP120DryGroundSourceHashes.size()> wireIds;
};

// Order: andesite, stone, normal dirt, diorite, granite. Independently
// pinned stock BDS and Cloudburst, including both actual 594 builds.
inline constexpr std::array<P120DryGroundTarget, 6> kP120DryGroundTargets{{
    {589U, false, 0x1f, {1748U, 1743U, 8918U, 1746U, 1744U}},
    {594U, false, 0x1f, {1752U, 1747U, 8899U, 1750U, 1748U}},
    {618U, true, 0x1f, {0x63b46f60U, 0x9a4fc1cbU, 0x680b9126U, 0x3cdec0deU, 0xd22cd86eU}},
    {622U, true, 0x1f, {0x63b46f60U, 0x9a4fc1cbU, 0x680b9126U, 0x3cdec0deU, 0xd22cd86eU}},
    {630U, true, 0x04, {0U, 0U, 0x680b9126U, 0U, 0U}},
    {649U, false, 0x04, {0U, 0U, 9568U, 0U, 0U}},
}};

[[nodiscard]] constexpr unsigned P120DryGroundRowBit(std::uint32_t sourceHash) {
    switch (sourceHash) {
    case kP120DryGroundSourceHashes[0]: return 1U << 0;
    case kP120DryGroundSourceHashes[1]: return 1U << 1;
    case kP120DryGroundSourceHashes[2]: return 1U << 2;
    case kP120DryGroundSourceHashes[3]: return 1U << 3;
    case kP120DryGroundSourceHashes[4]: return 1U << 4;
    default: return 0;
    }
}

[[nodiscard]] constexpr const P120DryGroundTarget* FindP120DryGroundTarget(
    std::uint32_t protocol, bool targetStateHashes) {
    for (const auto& t : kP120DryGroundTargets)
        if (t.protocol == protocol && t.stateHashes == targetStateHashes) return &t;
    return nullptr;
}

} // namespace detail

class P120ReviewedOverlayDryGroundProof {
public:
    // Only bind during the same verified storage rewrite. This is not a
    // general mapper, an unchanged-state check, or a source/session pin.
    [[nodiscard]] constexpr std::optional<std::uint32_t> project(std::uint32_t sourceHash) const {
        if (!(detail::P120DryGroundRowBit(sourceHash) & mReferenced)) return std::nullopt;
        for (std::size_t i = 0; i < detail::kP120DryGroundSourceHashes.size(); ++i)
            if (detail::kP120DryGroundSourceHashes[i] == sourceHash) return mTarget->wireIds[i];
        return std::nullopt;
    }

private:
    constexpr P120ReviewedOverlayDryGroundProof(
        const detail::P120DryGroundTarget& target, unsigned referenced)
        : mTarget(&target), mReferenced(referenced) {}

    friend std::optional<P120ReviewedOverlayDryGroundProof> VerifyP2225P120ReviewedOverlayDryGround(
        const NetworkSubChunkView&, std::uint32_t, bool, P120ReviewedOverlayDryGroundContext);

    const detail::P120DryGroundTarget* mTarget;
    unsigned mReferenced;
};

// Within the unchanged water-overlay policy, a reviewed migrated primary ID
// must occur in just one palette slot, must be referenced, and its every
// occurrence must have real air in storage 1. Empty successful proof means
// no historical rows were needed. The caller still maps all other slots
// with typed identity, and must not pass any unknown ID or air approximation.
[[nodiscard]] inline std::optional<P120ReviewedOverlayDryGroundProof> VerifyP2225P120ReviewedOverlayDryGround(
    const NetworkSubChunkView& storage, std::uint32_t protocol, bool targetStateHashes,
    P120ReviewedOverlayDryGroundContext context) {
    using namespace detail;
    const auto* target = FindP120DryGroundTarget(protocol, targetStateHashes);
    if (!target || context.dimension != 0 || !context.verifiedNativeSource || !context.verifiedNoBlockEntities)
        return std::nullopt;

    unsigned primaryRows = 0;
    unsigned referencedDryRows = 0;
    if (!storage.allTwoLayerBlocksMatch(
        [&](std::size_t layer, std::uint32_t sourceHash) {
            if (layer == 1) return sourceHash == kP2225ReviewedP120OverlayAir ||
                sourceHash == kP2225ReviewedP120OverlaySourceWater;
            const auto row = P120DryGroundRowBit(sourceHash) & target->enabledRows;
            if (primaryRows & row) return false; // Same migrating ID in two slots.
            primaryRows |= row;
            return true;
        },
        [&](std::uint32_t primary, std::uint32_t overlay) {
            if (overlay == kP2225ReviewedP120OverlayAir) {
                if (referencedDryRows != primaryRows)
                    referencedDryRows |= P120DryGroundRowBit(primary) & primaryRows;
                return true;
            }
            // A migrating solid can never be co-located with water.
            if (context.reviewedPlantWater && context.reviewedPlantWater->permitsReviewedWaterPair(storage, primary, overlay))
                return true;
            return overlay == kP2225ReviewedP120OverlaySourceWater &&
                (primary == kP2225ReviewedP120OverlayDownBubble ||
                    primary == kP2225ReviewedP120OverlayLichenFace4 ||
                    primary == kP2225ReviewedP120OverlayLichenFace32);
        }) || referencedDryRows != primaryRows)
        return std::nullopt;
    return P120ReviewedOverlayDryGroundProof{*target, referencedDryRows};
}

} // namespace magicstar::packet_adapters
