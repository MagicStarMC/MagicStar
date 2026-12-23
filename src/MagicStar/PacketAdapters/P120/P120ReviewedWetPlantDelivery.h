#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "MagicStar/PacketAdapters/P120/P120ReadOnlyPlantTargets.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedMixedFernParityTargets.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedMixedLeafLichenTargets.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedWaterOverlay.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedWetAnvilTargets.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedWetPlantTargets.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedWetLichenFaces.h"
#include "MagicStar/PacketAdapters/P120/P120UnsupportedTerrainAir.h"
#include "MagicStar/PacketAdapters/P120/P671PrimaryHeightPreview.h"

namespace magicstar::packet_adapters::detail {

enum class P120WetSmallFernPolicy {
    Disabled, Canonical, EarlyOrdinalVisual, P662AirVisual
};

struct P120ExactWetPlantOptions {
    bool allowWetPlants = false;
    bool keepPrimaryType2 = false;
    bool visualOnlyEarly = false; // Distinct 589/594 audited outline difference, never an exact-mode claim.
    bool allowCrossSectionPairs = false;
    bool keepWetPrimaryType2 = false;
    bool allowWetAnvil = false;
    bool hideDryBush = false;
    P120WetSmallFernPolicy smallFern = P120WetSmallFernPolicy::Disabled;
    bool allowWetLichenMask1 = false;
    bool hideMixedDryLeaf = false;
    bool reviewLichenFernBush = false; // Independent #174 combination, not a standalone state allowance.
    bool reviewUnusedDryFire = false; // Another disjoint, complete first reply.

    [[nodiscard]] constexpr bool wantsMixedLeafLichen() const {
        return hideMixedDryLeaf || (!reviewLichenFernBush && allowWetLichenMask1);
    }

    [[nodiscard]] constexpr bool mixedLeafLichen() const {
        return allowWetLichenMask1 && hideMixedDryLeaf && allowCrossSectionPairs && keepWetPrimaryType2 &&
            !allowWetAnvil && !hideDryBush && smallFern == P120WetSmallFernPolicy::Disabled;
    }

    [[nodiscard]] constexpr bool lichenFernBush() const {
        return reviewLichenFernBush && allowWetPlants && keepPrimaryType2 &&
            allowCrossSectionPairs && keepWetPrimaryType2 && hideDryBush &&
            !allowWetAnvil && allowWetLichenMask1 && !hideMixedDryLeaf &&
            smallFern != P120WetSmallFernPolicy::Disabled;
    }

    [[nodiscard]] constexpr bool unusedDryFire() const {
        return reviewUnusedDryFire && !reviewLichenFernBush && allowWetPlants && keepPrimaryType2 &&
            allowCrossSectionPairs && keepWetPrimaryType2 && hideDryBush && !allowWetAnvil &&
            !wantsMixedLeafLichen() && smallFern == P120WetSmallFernPolicy::Disabled;
    }

    [[nodiscard]] constexpr bool wetCombination() const {
        if (reviewUnusedDryFire) return unusedDryFire();
        if (reviewLichenFernBush) return lichenFernBush();
        return allowCrossSectionPairs && keepWetPrimaryType2 &&
            (wantsMixedLeafLichen() ? mixedLeafLichen() : allowWetAnvil != hideDryBush);
    }
    [[nodiscard]] constexpr bool enabled() const {
        return allowWetPlants || keepPrimaryType2 || smallFern != P120WetSmallFernPolicy::Disabled;
    }
};

// Only the exact native propertyless bush state. The reviewed stock
// state is non-colliding and unlit; it still supports native targeting/
// shearing, so the caller must keep the existing read-only input gate.
inline constexpr std::uint32_t kP2225ReviewedDryBushHash = 0xb0816dabU;

[[nodiscard]] inline std::size_t P120ReferencedDryBushCount(const NetworkSubChunkView& source) {
    if (source.layerCount() != 1) return 0;
    // Called only after this complete dry entry saw the bush in its actual
    // palette. The existing walker can prove that the unique source slot
    // has real voxels; no bytes from this deliberately incomplete remap
    // leave the proof.
    std::string ignored;
    NetworkSubChunkRewriteDiagnostics proof;
    const bool complete = source.rewritePalettes([](std::uint32_t id) -> std::optional<std::uint32_t> {
        if (id == kP2225ReviewedDryBushHash) return std::nullopt;
        return id;
    }, ignored, &proof);
    return !complete && proof.failure == NetworkSubChunkRewriteFailure::MappingUnavailable &&
        proof.layerIndex == 0 && proof.sourceId == kP2225ReviewedDryBushHash &&
        proof.failedSlots == 1 && proof.referencedFailedSlots == 1 ? proof.referencedVoxelCount : 0;
}

[[nodiscard]] inline bool P120HasReferencedDryBush(const NetworkSubChunkView& source) {
    return P120ReferencedDryBushCount(source) != 0;
}

struct P120WetVerticalBoundary {
    std::array<std::uint64_t, 4> lowerAtTop{};
    std::array<std::uint64_t, 4> upperAtBottom{};

    static void set(std::array<std::uint64_t, 4>& bits, std::size_t xz) {
        bits[xz / 64U] |= std::uint64_t{1} << (xz % 64U);
    }
};
static_assert(sizeof(P120WetVerticalBoundary) == 64);

// Both directions must match the full 256-cell X/Z bitmap, and both entries
// must be present in the same original #174. Relative positions share its
// center; the caller has already independently checked the actual absolute
// X/Z and signed Y against the native storage and the Overworld bounds.
[[nodiscard]] inline bool P120MatchWholeWetVerticalBoundaries(
    std::span<const std::uint32_t> offsets, std::span<const P120WetVerticalBoundary> boundaries) {
    constexpr std::size_t maxEntries = 1024;
    if (offsets.empty() || offsets.size() > maxEntries || offsets.size() != boundaries.size())
        return false;
    std::array<std::uint16_t, maxEntries> order{};
    for (std::size_t i = 0; i < offsets.size(); ++i) order[i] = static_cast<std::uint16_t>(i);
    const auto end = order.begin() + offsets.size();
    std::sort(order.begin(), end, [&](auto a, auto b) { return offsets[a] < offsets[b]; });
    if (std::adjacent_find(order.begin(), end, [&](auto a, auto b) { return offsets[a] == offsets[b]; }) != end)
        return false;

    constexpr std::array<std::uint64_t, 4> empty{};
    bool found = false;
    for (std::size_t i = 0; i < boundaries.size(); ++i) {
        const auto key = offsets[i];
        const auto y = static_cast<int>(
            std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(key >> 8U)));
        const auto matches = [&](const std::array<std::uint64_t, 4>& source, int step) {
            if (source == empty) return true;
            found = true;
            const int next = y + step;
            if (next < -128 || next > 127) return false;
            const auto wanted = (key & 0xff00ffU) | (std::uint32_t{static_cast<std::uint8_t>(next)} << 8U);
            const auto pos = std::lower_bound(order.begin(), end, wanted,
                [&](auto index, auto value) { return offsets[index] < value; });
            if (pos == end || offsets[*pos] != wanted) return false;
            const auto& partner = boundaries[*pos];
            return source == (step > 0 ? partner.upperAtBottom : partner.lowerAtTop);
        };
        if (!matches(boundaries[i].lowerAtTop, 1) || !matches(boundaries[i].upperAtBottom, -1)) return false;
    }
    return found;
}

// Match only the two audited outline-different ordinal profiles. This
// is a data lookup, never a substitute for the native read-only request gate.
[[nodiscard]] constexpr const P120AuditedWetPlantTarget* P120EarlyReadOnlyWetPlantVisualTarget(
    std::uint32_t protocol, bool stateHashes) {
    if (stateHashes || (protocol != 589U && protocol != 594U)) return nullptr;
    const auto* audited = GetP120AuditedWetPlantTarget(protocol, stateHashes);
    return audited && !audited->sameVisualAndSelectionBoxes ? audited : nullptr;
}

[[nodiscard]] constexpr unsigned P120WetPlantStateBit(std::uint32_t source) {
    switch (source) {
    case kP2225ReviewedWetSingleSeagrassHash: return 1U;
    case kP2225ReviewedWetLowerSeagrassHash: return 2U;
    case kP2225ReviewedWetUpperSeagrassHash: return 4U;
    case kP2225ReviewedWetLichenMask16Hash: return 8U;
    default: return 0U;
    }
}

// Modern flattening can represent historic fern or snow, so use only the
// canonical stock fern shape as an explicit visual approximation. Do not
// reuse a dry caller's context or claim exact historical round-trip.
inline constexpr std::uint32_t kP2225ReviewedWetSmallFernHash = kP2225ReviewedMixedSmallFernHash;

[[nodiscard]] constexpr std::optional<std::uint32_t> P120ReviewedWetSmallFernTarget(
    std::uint32_t protocol, bool hashes) {
    if (protocol == 671U) return hashes ? std::optional{0x33dc77e8U} : std::nullopt;
    if (protocol != 618U && protocol != 622U && protocol != 630U && protocol != 649U) return std::nullopt;
    const auto* target = FindP120ReviewedPlantTarget(protocol, hashes);
    const auto wanted = protocol == 649U ? 2389U : 0x33dc77e8U;
    if (!target || target->fern != wanted) return std::nullopt;
    return wanted;
}

// The existing five, early canonical-only ordinals and P662's true AIR
// never substitute for one another, regardless of the native state hash.
[[nodiscard]] constexpr std::optional<std::uint32_t> P120ScopedWetSmallFernTarget(
    P120WetSmallFernPolicy policy, std::uint32_t protocol, bool hashes) {
    switch (policy) {
    case P120WetSmallFernPolicy::Canonical: return P120ReviewedWetSmallFernTarget(protocol, hashes);
    case P120WetSmallFernPolicy::EarlyOrdinalVisual:
        if (const auto* target = GetP120ReviewedEarlyMixedFernTarget(protocol, hashes)) return target->canonicalFern;
        return std::nullopt;
    case P120WetSmallFernPolicy::P662AirVisual: return GetP662ReviewedMixedSmallFernAirTarget(protocol, hashes);
    default: return std::nullopt;
    }
}

// This mixed-storage preview needs only two existing exact 671
// historical soil names. Their ordinary aliases stay separately scoped.
[[nodiscard]] constexpr unsigned P671WetPlantDrySoilBit(std::uint32_t source) {
    if (source == 0x824eef86U) return 1U; // normal dirt, not coarse dirt
    if (source == 0x08437963U) return 2U; // normal sand, not red sand
    return 0U;
}

// Track source slot identities, not old IDs. Several distinct native leaves
// can become true old AIR without collapsing any palette slot or voxel index.
[[nodiscard]] constexpr unsigned P120MixedDryLeafSlotBit(std::uint32_t source) {
    static_assert(kP120ReviewedMixedDryLeafMaxSlots <= 16);
    for (std::size_t slot = 0; slot < kP2225ReviewedMixedDryLeafHashes.size(); ++slot)
        if (source == kP2225ReviewedMixedDryLeafHashes[slot]) return 1U << slot;
    return 0;
}

struct P120MixedLeafLichenUse {
    unsigned leafSlots = 0;
    unsigned leafReferences = 0;
    bool wetLichen = false;

    [[nodiscard]] constexpr bool add(const P120MixedLeafLichenUse& entry) {
        if ((leafSlots & entry.leafSlots) != 0 ||
            std::popcount(leafSlots | entry.leafSlots) > kP120ReviewedMixedDryLeafMaxSlots ||
            leafReferences + entry.leafReferences > kP120ReviewedMixedDryLeafMaxReferences) return false;
        leafSlots |= entry.leafSlots;
        leafReferences += entry.leafReferences;
        wetLichen |= entry.wetLichen;
        return true;
    }

    [[nodiscard]] constexpr bool consumedBoth() const { return wetLichen && leafReferences != 0; }
};

// This combination permits one actual wet fern slot/ref and only the two
// newly reviewed true-water lichen faces, with independent packet limits.
struct P120WetLichenFernUse {
    unsigned knownFace1 = 0, face2 = 0, face8 = 0, fern = 0;

    [[nodiscard]] constexpr bool add(const P120WetLichenFernUse& rhs) {
        if (knownFace1 + rhs.knownFace1 > 1U || face2 + rhs.face2 > 1U ||
            face8 + rhs.face8 > 3U || fern + rhs.fern > 1U) return false;
        knownFace1 += rhs.knownFace1;
        face2 += rhs.face2;
        face8 += rhs.face8;
        fern += rhs.fern;
        return true;
    }
    [[nodiscard]] constexpr bool permits(std::uint32_t source) const {
        return (source == kP2225WetLichenMask2 && face2 != 0) ||
               (source == kP2225WetLichenMask8 && face8 != 0);
    }
    [[nodiscard]] constexpr bool complete() const { return knownFace1 == 1U && face2 != 0 && face8 != 0 && fern == 1U; }
};

class P120WetPlantOverlayProof {
public:
    [[nodiscard]] constexpr bool usedReviewedPlants() const { return mReferenced != 0; }
    [[nodiscard]] constexpr bool usedBothTallSeagrassHalves() const {
        constexpr unsigned tall = P120WetPlantStateBit(kP2225ReviewedWetLowerSeagrassHash) |
                                  P120WetPlantStateBit(kP2225ReviewedWetUpperSeagrassHash);
        return (mReferenced & tall) == tall;
    }
    [[nodiscard]] constexpr bool usedReviewedAnvil() const { return mAnvilTarget != nullptr; }
    [[nodiscard]] constexpr bool usedAdditionalWaterPairs() const {
        return usedReviewedPlants() || usedReviewedAnvil() || mMixedUse.wetLichen ||
            mLichenFernUse.face2 != 0 || mLichenFernUse.face8 != 0;
    }
    [[nodiscard]] constexpr bool usedWetSmallFernVisual() const { return mFern.has_value(); }
    [[nodiscard]] constexpr bool usedScopedWetMapping() const {
        return usedAdditionalWaterPairs() || usedWetSmallFernVisual() || mMixedUse.leafSlots != 0;
    }
    [[nodiscard]] constexpr const P120MixedLeafLichenUse& mixedLeafLichenUse() const { return mMixedUse; }
    [[nodiscard]] constexpr const P120WetLichenFernUse& lichenFernUse() const { return mLichenFernUse; }

    [[nodiscard]] constexpr bool permitsReviewedWaterPair(
        const NetworkSubChunkView& source, std::uint32_t primary, std::uint32_t overlay) const {
        return mSource == &source && overlay == kP2225ReviewedP120OverlaySourceWater &&
            ((P120WetPlantStateBit(primary) & mReferenced) != 0 ||
             (usedReviewedAnvil() && primary == kP2225ReviewedWetSouthAnvilHash) ||
             (mMixedUse.wetLichen && primary == kP2225ReviewedWetLichenMask1Hash) ||
             mLichenFernUse.permits(primary));
    }

    [[nodiscard]] constexpr bool permitsExistingP671SoilUnderAir(
        const NetworkSubChunkView& source, std::uint32_t id) const {
        return mSource == &source && mTarget->protocol == 671U && usedScopedWetMapping() &&
            (P671WetPlantDrySoilBit(id) & mProvenDry671) != 0;
    }

    // A numeric mapping is valid only while rewriting this exact original
    // storage. The original second storage never contains a plant ID.
    [[nodiscard]] constexpr std::optional<std::uint32_t> project(std::uint32_t source) const {
        if (mAnvilTarget && source == kP2225ReviewedWetSouthAnvilHash) return mAnvilTarget->undamagedSouthAnvil;
        if (source == kP2225ReviewedWetSmallFernHash) return mFern;
        if (mMixedUse.wetLichen && source == kP2225ReviewedWetLichenMask1Hash) return mLichenTarget->lichenMask1;
        if (mExtraLichen && mLichenFernUse.permits(source))
            return source == kP2225WetLichenMask2 ? mExtraLichen->face2 : mExtraLichen->face8;
        if (mMixedUse.leafSlots && (mMixedUse.leafSlots & P120MixedDryLeafSlotBit(source))) return mMixedLeafAir;
        switch (P120WetPlantStateBit(source) & mReferenced) {
        case 1: return mTarget->singleSeagrass;
        case 2: return mTarget->lowerSeagrass;
        case 4: return mTarget->upperSeagrass;
        case 8: return mTarget->lichenMask16;
        default: return std::nullopt;
        }
    }

private:
    constexpr P120WetPlantOverlayProof(const NetworkSubChunkView& source,
        const P120AuditedWetPlantTarget* target, const P120ReviewedWetAnvilTarget* anvilTarget,
        unsigned referenced, unsigned provenDry671, std::optional<std::uint32_t> fern,
        const P120ReviewedWetLichenMask1Target* lichenTarget, std::optional<std::uint32_t> mixedLeafAir,
        P120MixedLeafLichenUse mixedUse, const P120WetLichenFacesTarget* extraLichen,
        P120WetLichenFernUse lichenFernUse)
        : mSource(&source), mTarget(target), mAnvilTarget(anvilTarget),
          mReferenced(referenced), mProvenDry671(provenDry671), mFern(fern),
          mLichenTarget(lichenTarget), mMixedLeafAir(mixedLeafAir), mMixedUse(mixedUse),
          mExtraLichen(extraLichen), mLichenFernUse(lichenFernUse) {}

    friend std::optional<P120WetPlantOverlayProof> VerifyP120WetPlantOverlay(
        const NetworkSubChunkView&, std::uint32_t, bool, bool, bool, bool,
        P120WetVerticalBoundary*, P120WetSmallFernPolicy, bool, bool, bool);

    const NetworkSubChunkView* mSource;
    const P120AuditedWetPlantTarget* mTarget;
    const P120ReviewedWetAnvilTarget* mAnvilTarget;
    unsigned mReferenced;
    unsigned mProvenDry671;
    std::optional<std::uint32_t> mFern;
    const P120ReviewedWetLichenMask1Target* mLichenTarget;
    std::optional<std::uint32_t> mMixedLeafAir;
    P120MixedLeafLichenUse mMixedUse;
    const P120WetLichenFacesTarget* mExtraLichen;
    P120WetLichenFernUse mLichenFernUse;
};

// The caller already checked full, tail-free original storage, the
// Overworld position, and the genuine first-reply/published-mode witness.
// The walker visits positions in native (x << 8) | (z << 4) | y order. A
// lower must immediately precede its upper in the same storage or, only
// when the separate caller requests a bitmap, mark the actual top/bottom
// boundary for full equality against another represented original entry.
// Both halves, the one optional anvil and the exact mask-1 lichen require
// native source water. The separate mixed-leaf rule visits every reference
// to its distinct source slots and can only hide leaves above true AIR.
[[nodiscard]] inline std::optional<P120WetPlantOverlayProof> VerifyP120WetPlantOverlay(
    const NetworkSubChunkView& storage, std::uint32_t protocol, bool hashes, bool plantsOptedIn,
    bool visualOnlyEarly = false, bool anvilOptedIn = false, P120WetVerticalBoundary* boundary = nullptr,
    P120WetSmallFernPolicy fernPolicy = P120WetSmallFernPolicy::Disabled, bool mixedLeafLichen = false,
    bool lichenFernBush = false, bool unusedDryFire = false) {
    const auto* target = visualOnlyEarly ? P120EarlyReadOnlyWetPlantVisualTarget(protocol, hashes)
                                        : GetP120ReviewedWetPlantTarget(protocol, hashes);
    const auto* anvilTarget = anvilOptedIn ? GetP120ReviewedWetAnvilTarget(protocol, hashes) : nullptr;
    const bool fernOptedIn = fernPolicy != P120WetSmallFernPolicy::Disabled;
    const auto fernTarget = P120ScopedWetSmallFernTarget(fernPolicy, protocol, hashes);
    const bool fernUsesEarlierVisual = fernPolicy == P120WetSmallFernPolicy::EarlyOrdinalVisual;
    const auto* lichenTarget = mixedLeafLichen || lichenFernBush
        ? GetP120ReviewedWetLichenMask1Target(protocol, hashes) : nullptr;
    const auto mixedLeafAir = mixedLeafLichen ? GetP120ReviewedAirNetworkId(protocol, hashes) : std::nullopt;
    const auto* extraLichen = lichenFernBush || unusedDryFire ? P120WetLichenFacesFor(protocol, hashes) : nullptr;
    const auto hasExtraFace = [&](std::uint32_t id) {
        return extraLichen && (id == kP2225WetLichenMask2 || (lichenFernBush && id == kP2225WetLichenMask8));
    };
    if (!target || (anvilOptedIn && !anvilTarget) ||
        (unusedDryFire && (!extraLichen || !boundary || !plantsOptedIn ||
                           lichenFernBush || mixedLeafLichen || anvilOptedIn || fernOptedIn)) ||
        (lichenFernBush && (!extraLichen || !lichenTarget || !boundary || !fernOptedIn || !plantsOptedIn ||
                            mixedLeafLichen || anvilOptedIn)) ||
        (fernOptedIn && (!fernTarget || !plantsOptedIn || anvilOptedIn || (boundary && !lichenFernBush) ||
                         visualOnlyEarly != fernUsesEarlierVisual)) ||
        (mixedLeafLichen && (!lichenTarget || !mixedLeafAir || !plantsOptedIn || !boundary ||
                             anvilOptedIn || fernOptedIn))) return std::nullopt;
    P120WetVerticalBoundary actualBoundary;
    bool declaredAnvil = false;
    bool referencedAnvil = false;
    bool declaredFern = false;
    bool referencedFern = false;
    bool declaredWetLichen = false;
    unsigned declaredMixedLeafSlots = 0;
    P120MixedLeafLichenUse mixedUse;
    P120WetLichenFernUse lichenFernUse;
    bool declaredFace2 = false, declaredFace8 = false;
    unsigned declared = 0;
    unsigned referenced = 0;
    unsigned dryDeclared671 = 0;
    unsigned dryDuplicate671 = 0;
    unsigned dryReferenced671 = 0;
    std::size_t position = 0;
    bool waitingForUpper = false;
    if (!storage.allTwoLayerBlocksMatch(
        [&](std::size_t layer, std::uint32_t id) {
            if (layer == 1) return id == kP2225ReviewedP120OverlayAir || id == kP2225ReviewedP120OverlaySourceWater;
            if (id == kP2225ReviewedWetSouthAnvilHash && anvilOptedIn) {
                if (declaredAnvil) return false;
                declaredAnvil = true;
            }
            if (id == kP2225ReviewedWetSmallFernHash && fernOptedIn) {
                if (declaredFern) return false;
                declaredFern = true;
            }
            if (hasExtraFace(id)) {
                auto& slot = id == kP2225WetLichenMask2 ? declaredFace2 : declaredFace8;
                if (slot) return false;
                slot = true;
            }
            if (lichenTarget && id == kP2225ReviewedWetLichenMask1Hash) {
                if (declaredWetLichen) return false;
                declaredWetLichen = true;
            }
            if (mixedLeafLichen) {
                const unsigned leaf = P120MixedDryLeafSlotBit(id);
                if (declaredMixedLeafSlots & leaf) return false;
                declaredMixedLeafSlots |= leaf;
            }
            const unsigned kind = P120WetPlantStateBit(id);
            if (kind && (!plantsOptedIn || (declared & kind))) return false;
            declared |= kind;
            if (protocol == 671U) {
                const unsigned soil = P671WetPlantDrySoilBit(id);
                dryDuplicate671 |= dryDeclared671 & soil;
                dryDeclared671 |= soil;
            }
            return true;
        },
        [&](std::uint32_t primary, std::uint32_t overlay) {
            const auto xz = position >> 4U;
            const auto localY = position++ & 15U;
            const bool lower = primary == kP2225ReviewedWetLowerSeagrassHash;
            const bool upper = primary == kP2225ReviewedWetUpperSeagrassHash;
            if (upper && localY == 0U) {
                if (!boundary || waitingForUpper) return false;
                P120WetVerticalBoundary::set(actualBoundary.upperAtBottom, xz);
            } else if (upper != waitingForUpper) return false;
            if (lower && localY == 15U) {
                if (!boundary) return false;
                P120WetVerticalBoundary::set(actualBoundary.lowerAtTop, xz);
                waitingForUpper = false;
            } else waitingForUpper = lower;
            if (primary == kP2225ReviewedWetSouthAnvilHash && anvilOptedIn) {
                if (overlay != kP2225ReviewedP120OverlaySourceWater) return false;
                referencedAnvil = true;
                return true;
            }
            if (primary == kP2225ReviewedWetSmallFernHash && fernOptedIn) {
                if (overlay != kP2225ReviewedP120OverlayAir ||
                    (extraLichen && ++lichenFernUse.fern > 1U)) return false;
                referencedFern = true;
                return true;
            }
            if (hasExtraFace(primary)) {
                if (overlay != kP2225ReviewedP120OverlaySourceWater) return false;
                return primary == kP2225WetLichenMask2 ? ++lichenFernUse.face2 <= (unusedDryFire ? 3U : 1U)
                                                        : ++lichenFernUse.face8 <= 3U;
            }
            if (declaredWetLichen && primary == kP2225ReviewedWetLichenMask1Hash) {
                if (overlay != kP2225ReviewedP120OverlaySourceWater ||
                    (extraLichen && ++lichenFernUse.knownFace1 > 1U)) return false;
                mixedUse.wetLichen = true;
                return true;
            }
            if (declaredMixedLeafSlots) {
                const unsigned leaf = P120MixedDryLeafSlotBit(primary);
                if (leaf) {
                    if (overlay != kP2225ReviewedP120OverlayAir ||
                        ++mixedUse.leafReferences > kP120ReviewedMixedDryLeafMaxReferences) return false;
                    mixedUse.leafSlots |= leaf;
                    return true;
                }
            }
            const unsigned kind = P120WetPlantStateBit(primary);
            if (kind) {
                if (overlay != kP2225ReviewedP120OverlaySourceWater) return false;
                referenced |= kind;
                return true;
            }
            if (overlay == kP2225ReviewedP120OverlayAir) {
                dryReferenced671 |= P671WetPlantDrySoilBit(primary) & dryDeclared671;
                return true;
            }
            return overlay == kP2225ReviewedP120OverlaySourceWater &&
                (primary == kP2225ReviewedP120OverlayDownBubble ||
                 primary == kP2225ReviewedP120OverlayLichenFace4 ||
                 primary == kP2225ReviewedP120OverlayLichenFace32);
        }) || waitingForUpper || position != 4096U || declared != referenced ||
             declaredAnvil != referencedAnvil || declaredFern != referencedFern ||
             declaredWetLichen != mixedUse.wetLichen || declaredMixedLeafSlots != mixedUse.leafSlots ||
             declaredFace2 != (lichenFernUse.face2 != 0) || declaredFace8 != (lichenFernUse.face8 != 0))
        return std::nullopt;

    if (boundary) *boundary = actualBoundary;
    return P120WetPlantOverlayProof(
        storage, target, referencedAnvil ? anvilTarget : nullptr, referenced, dryReferenced671 & ~dryDuplicate671,
        referencedFern ? fernTarget : std::nullopt, lichenTarget, mixedLeafAir, mixedUse, extraLichen, lichenFernUse);
}

[[nodiscard]] inline bool P120IsReviewedFernPrimary(const P2225SubChunkEntryView& entry) {
    return P671HasCanonicalHeightRows(entry.maps[0]) && P671HasCanonicalHeightRows(entry.maps[1]) &&
        entry.maps[0].rows != entry.maps[1].rows;
}

// This certifies only the original two map fields, not the section's
// storage, authority or tail. The old output uses the original type byte
// 2 and emits no height rows; it never turns the render map into primary.
[[nodiscard]] inline bool P120IsReviewedType2Primary(const P2225SubChunkEntryView& entry) {
    return entry.maps[0].type == 2 && !entry.maps[0].rows && P671HasCanonicalHeightRows(entry.maps[1]);
}

} // namespace magicstar::packet_adapters::detail
