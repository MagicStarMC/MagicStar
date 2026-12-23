#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P120/P120ReviewedOverlayDryGround.h"

namespace magicstar::packet_adapters {

struct P120ReviewedOverlayDrySandGrassOptions {
    bool sand = false;
    bool grass = false;
};

namespace detail {
// Normal sand and full grass block only, independently pinned as typed
// native and published target states. The older normal sand has a String
// sand_type; the older grass is propertyless. 662 retains grass_block.
inline constexpr std::uint32_t kP2225ReviewedNormalSand = 0x08437963U;
inline constexpr std::uint32_t kP2225ReviewedGrassBlock = 0xde3128b4U;
inline constexpr std::uint32_t kP120ReviewedLegacyNormalSand = 0xe64f91deU;
inline constexpr std::uint32_t kP120ReviewedLegacyGrass = 0x91d0b284U;
struct P120ReviewedOverlayDrySandGrassTarget {
    std::uint32_t protocol;
    bool stateHashes;
    std::uint32_t sand;
    std::optional<std::uint32_t> grass;
};

// Actual stock BDS .0.01/.11.01/.15.01/.61.01 ordinals (both 594 builds
// agree), independently cross-checked with their Cloudburst palettes.
inline constexpr std::array<P120ReviewedOverlayDrySandGrassTarget, 7> kP120ReviewedOverlayDrySandGrassTargets{{
    {589U, false, 6456U, 11372U},
    {594U, false, 6448U, 11364U},
    {618U, true, kP120ReviewedLegacyNormalSand, kP120ReviewedLegacyGrass},
    {622U, true, kP120ReviewedLegacyNormalSand, kP120ReviewedLegacyGrass},
    {630U, true, kP120ReviewedLegacyNormalSand, kP120ReviewedLegacyGrass},
    {649U, false, 6992U, 12192U},
    {662U, true, kP120ReviewedLegacyNormalSand, std::nullopt},
}};

[[nodiscard]] constexpr const P120ReviewedOverlayDrySandGrassTarget* FindP120ReviewedOverlayDrySandGrassTarget(
    std::uint32_t protocol, bool targetStateHashes) {
    for (const auto& t : kP120ReviewedOverlayDrySandGrassTargets)
        if (t.protocol == protocol && t.stateHashes == targetStateHashes) return &t;
    return nullptr;
}

[[nodiscard]] constexpr unsigned P120ReviewedDrySandGrassRowBit(std::uint32_t sourceHash) {
    if (sourceHash == kP2225ReviewedNormalSand) return 1U;
    if (sourceHash == kP2225ReviewedGrassBlock) return 2U;
    return 0U;
}

} // namespace detail

[[nodiscard]] constexpr bool HasP120ReviewedOverlayDrySand(
    std::uint32_t targetProtocol, bool targetStateHashes) {
    return detail::FindP120ReviewedOverlayDrySandGrassTarget(targetProtocol, targetStateHashes) != nullptr;
}

[[nodiscard]] constexpr bool HasP120ReviewedOverlayDryGrass(
    std::uint32_t targetProtocol, bool targetStateHashes) {
    const auto* target = detail::FindP120ReviewedOverlayDrySandGrassTarget(targetProtocol, targetStateHashes);
    return target && target->grass.has_value();
}

class P120ReviewedOverlayDrySandGrassProof {
public:
    // Usable only while rewriting the same verified source storage in the
    // selected target mode. This is not a reverse or general palette map.
    [[nodiscard]] constexpr std::optional<std::uint32_t> project(std::uint32_t sourceHash) const {
        using namespace detail;
        const auto bit = P120ReviewedDrySandGrassRowBit(sourceHash) & mReferenced;
        if (bit == 1U) return mTarget->sand;
        if (bit == 2U) return mTarget->grass;
        return std::nullopt;
    }

private:
    constexpr P120ReviewedOverlayDrySandGrassProof(
        unsigned referenced, const detail::P120ReviewedOverlayDrySandGrassTarget& target)
        : mReferenced(referenced), mTarget(&target) {}

    friend std::optional<P120ReviewedOverlayDrySandGrassProof> VerifyP2225P120ReviewedOverlayDrySandGrass(
        const NetworkSubChunkView&, std::uint32_t, bool, P120ReviewedOverlayDryGroundContext,
        P120ReviewedOverlayDrySandGrassOptions);

    unsigned mReferenced;
    const detail::P120ReviewedOverlayDrySandGrassTarget* mTarget;
};

// The reviewed primary palette ID must name a unique, used slot. Every
// occurrence must see native propertyless air in layer 1. A present
// applicable row with its option off is a rejection, not a passthrough.
// Keep both storage layers, and map all other slots via their own strict
// validators; source water is only accepted with the three already reviewed
// co-located primary states. This does not authorize sending a packet.
[[nodiscard]] inline std::optional<P120ReviewedOverlayDrySandGrassProof> VerifyP2225P120ReviewedOverlayDrySandGrass(
    const NetworkSubChunkView& storage, std::uint32_t protocol, bool targetStateHashes,
    P120ReviewedOverlayDryGroundContext context,
    P120ReviewedOverlayDrySandGrassOptions options = {}) {
    using namespace detail;
    const auto* target = FindP120ReviewedOverlayDrySandGrassTarget(protocol, targetStateHashes);
    if (!target || (options.grass && !target->grass) ||
        (!options.sand && !options.grass) || context.dimension != 0 ||
        !context.verifiedNativeSource || !context.verifiedNoBlockEntities)
        return std::nullopt;

    const auto applicable = target->grass ? 3U : 1U;
    const auto enabled = (options.sand ? 1U : 0U) | (options.grass ? 2U : 0U);
    unsigned primaryRows = 0;
    unsigned referencedDryRows = 0;
    if (!storage.allTwoLayerBlocksMatch(
        [&](std::size_t layer, std::uint32_t sourceHash) {
            if (layer == 1) return sourceHash == kP2225ReviewedP120OverlayAir ||
                sourceHash == kP2225ReviewedP120OverlaySourceWater;
            const auto row = P120ReviewedDrySandGrassRowBit(sourceHash) & applicable;
            if ((primaryRows & row) || (row & ~enabled)) return false;
            primaryRows |= row;
            return true;
        },
        [&](std::uint32_t primary, std::uint32_t overlay) {
            if (overlay == kP2225ReviewedP120OverlayAir) {
                if (referencedDryRows != primaryRows)
                    referencedDryRows |= P120ReviewedDrySandGrassRowBit(primary) & primaryRows;
                return true;
            }
            if (context.reviewedPlantWater && context.reviewedPlantWater->permitsReviewedWaterPair(storage, primary, overlay))
                return true;
            return overlay == kP2225ReviewedP120OverlaySourceWater &&
                (primary == kP2225ReviewedP120OverlayDownBubble ||
                    primary == kP2225ReviewedP120OverlayLichenFace4 ||
                    primary == kP2225ReviewedP120OverlayLichenFace32);
        }) || referencedDryRows != primaryRows)
        return std::nullopt;

    return P120ReviewedOverlayDrySandGrassProof{referencedDryRows, *target};
}

} // namespace magicstar::packet_adapters
