#pragma once

#include "MagicStar/PacketAdapters/P120/P671CompoundTerrainPreview.h"
#include "MagicStar/PacketAdapters/P120/P671ReadOnlyLeafTerrain.h"
#include "MagicStar/PacketAdapters/P120/P671ReadOnlyPlantProjection.h"

namespace magicstar::packet_adapters {

struct P671ReadOnlyVisualOptions {
    bool leafAir = false;
    bool plants = false;
    bool retainPrimaryHeight = false;
    bool retainPrimaryWhenBothExplicit = false;
    bool exactTwoLayerWater = false;
    bool reviewedDrySpawnerTail = false; // First genuine requested #174 and original compound witness only.
    bool reviewedWetPlants = false;
    bool retainPrimaryType2WithExplicitRender = false;
    bool reviewedCrossSectionWetPlants = false;
    bool retainWetPrimaryType2WithExplicitRender = false;
    bool reviewedWetSouthAnvil = false;
    bool reviewedDryBushAir = false;
    bool reviewedWetSmallFernVisual = false;
    bool reviewedWetLichenMask1 = false; // Independent true-water lichen shape in the mixed first reply.
    bool reviewedMixedDryLeafAir = false; // Independent visual-only AIR for five dry leaves under verified overlay AIR.
    bool reviewedWetLichenFernBush = false; // Separate complete first requested #174 only.
    bool reviewedUnusedDryFire = false; // Three reviewed zero-reference slots in a genuine first #174.

    [[nodiscard]] constexpr bool compoundEnabled() const { return retainPrimaryWhenBothExplicit || exactTwoLayerWater; }
    bool operator==(const P671ReadOnlyVisualOptions&) const = default;
};

struct P671ReadOnlyVisualProjection {
    P2225ChunkConversionStatus status = P2225ChunkConversionStatus::Unsupported;
    bool replacedVisualSlot = false; // Any leaf/plant approximation, never a delivery receipt.
    bool usedProtectedCompatibility = false; // Kept primary/overlay in the explicit protected path.
};

// Independent, explicitly selected 671-only settings. Plain leaf mode
// keeps its prior implementation. The primary-only case never remaps a
// block differently from the exact ordinary ground mapper.
[[nodiscard]] inline P671ReadOnlyVisualProjection ProjectP2225P671ReviewedDryVisualSnapshot(
    std::uint32_t packetId, std::string_view body, std::string& output,
    P671OrdinaryGroundNetworkIds publishedMode, P671ReadOnlyVisualOptions options) {
    using Status = P2225ChunkConversionStatus;
    if (publishedMode != P671OrdinaryGroundNetworkIds::StateHashes || (packetId != 58 && packetId != 174))
        return {};
    const bool useCompound = packetId == 174 && options.compoundEnabled();
    if (!useCompound && !options.plants && !options.retainPrimaryHeight && options.leafAir) {
        const auto result = ProjectP2225P671ReadOnlyLeafSnapshot(packetId, body, output, publishedMode);
        return {result.status, result.replacedLeafSlot};
    }
    if (packetId == 58 && !options.leafAir && !options.plants) return {};
    if (!useCompound && !options.leafAir && !options.plants && !options.retainPrimaryHeight) return {};
    if (body.size() > kP2225ChunkBodyBudget) return {Status::TooLarge, false};

    bool replacedVisualSlot = false;
    const auto project = [&](std::uint32_t id) {
        if (const auto exact = detail::ProjectP671ReviewedExactTerrain(id, publishedMode)) return exact;
        // In the compound path, the walker invokes this mapper only for
        // an already-validated complete, dry single-storage segment.
        constexpr P120ReviewedAirContext dry{0, 0, 1, true};
        std::optional<std::uint32_t> display;
        if (options.leafAir) display = ProjectP2225ReviewedP120Air(id, 671, true, dry);
        if (!display && options.plants) display = ProjectP2225ReviewedP671PlantDisplay(id, 671, true, dry);
        replacedVisualSlot |= display.has_value();
        return display;
    };
    if (useCompound) {
        auto result = detail::ConvertP671CompoundRequestedTerrain(body, output, publishedMode,
            options.retainPrimaryHeight, options.retainPrimaryWhenBothExplicit, options.exactTwoLayerWater, project);
        // Preserve all existing successes by construction. The second pass
        // only recognizes a distinct, all-dry shape with one reviewed tail.
        if (result.status == Status::Unsupported && options.reviewedDrySpawnerTail) {
            replacedVisualSlot = false;
            result = detail::ConvertP671CompoundRequestedTerrain(body, output, publishedMode,
                options.retainPrimaryHeight, options.retainPrimaryWhenBothExplicit, false, project,
                detail::P671CompoundTailPolicy::OneReviewedDrySpawner);
        }
        const detail::P120ExactWetPlantOptions wetPlants{
            options.reviewedWetPlants && options.exactTwoLayerWater,
            options.retainPrimaryType2WithExplicitRender};
        if (result.status == Status::Unsupported && wetPlants.enabled()) {
            replacedVisualSlot = false;
            result = detail::ConvertP671CompoundRequestedTerrain(body, output, publishedMode,
                options.retainPrimaryHeight, options.retainPrimaryWhenBothExplicit, options.exactTwoLayerWater, project,
                detail::P671CompoundTailPolicy::NoTail, wetPlants);
        }
        if (result.status == Status::Unsupported && wetPlants.allowWetPlants && wetPlants.keepPrimaryType2 &&
            options.reviewedCrossSectionWetPlants && options.retainWetPrimaryType2WithExplicitRender &&
            options.reviewedWetSouthAnvil) {
            replacedVisualSlot = false;
            auto combination = wetPlants;
            combination.allowCrossSectionPairs = true;
            combination.keepWetPrimaryType2 = true;
            combination.allowWetAnvil = true;
            result = detail::ConvertP671CompoundRequestedTerrain(body, output, publishedMode,
                options.retainPrimaryHeight, options.retainPrimaryWhenBothExplicit, options.exactTwoLayerWater, project,
                detail::P671CompoundTailPolicy::NoTail, combination);
        }
        if (result.status == Status::Unsupported && wetPlants.allowWetPlants && wetPlants.keepPrimaryType2 &&
            options.reviewedCrossSectionWetPlants && options.retainWetPrimaryType2WithExplicitRender &&
            options.reviewedDryBushAir) {
            replacedVisualSlot = false;
            auto combination = wetPlants;
            combination.allowCrossSectionPairs = true;
            combination.keepWetPrimaryType2 = true;
            combination.hideDryBush = true;
            result = detail::ConvertP671CompoundRequestedTerrain(body, output, publishedMode,
                options.retainPrimaryHeight, options.retainPrimaryWhenBothExplicit, options.exactTwoLayerWater, project,
                detail::P671CompoundTailPolicy::NoTail, combination);
        }
        if (result.status == Status::Unsupported && wetPlants.allowWetPlants &&
            options.retainPrimaryWhenBothExplicit && options.reviewedWetSmallFernVisual) {
            replacedVisualSlot = false;
            result = detail::ConvertP671CompoundRequestedTerrain(body, output, publishedMode,
                options.retainPrimaryHeight, options.retainPrimaryWhenBothExplicit, options.exactTwoLayerWater, project,
                detail::P671CompoundTailPolicy::NoTail,
                {.allowWetPlants = true, .smallFern = detail::P120WetSmallFernPolicy::Canonical});
        }
        if (result.status == Status::Unsupported && wetPlants.allowWetPlants && wetPlants.keepPrimaryType2 &&
            options.reviewedCrossSectionWetPlants && options.retainWetPrimaryType2WithExplicitRender &&
            options.reviewedWetLichenMask1 && options.reviewedMixedDryLeafAir) {
            replacedVisualSlot = false;
            auto combination = wetPlants;
            combination.allowCrossSectionPairs = true;
            combination.keepWetPrimaryType2 = true;
            combination.allowWetLichenMask1 = true;
            combination.hideMixedDryLeaf = true;
            result = detail::ConvertP671CompoundRequestedTerrain(body, output, publishedMode,
                options.retainPrimaryHeight, options.retainPrimaryWhenBothExplicit, options.exactTwoLayerWater, project,
                detail::P671CompoundTailPolicy::NoTail, combination);
        }
        if (result.status == Status::Unsupported && options.reviewedWetLichenFernBush &&
            wetPlants.allowWetPlants && wetPlants.keepPrimaryType2 && options.retainPrimaryWhenBothExplicit &&
            options.reviewedCrossSectionWetPlants && options.retainWetPrimaryType2WithExplicitRender &&
            options.reviewedDryBushAir && options.reviewedWetSmallFernVisual && options.reviewedWetLichenMask1) {
            replacedVisualSlot = false;
            auto combination = wetPlants;
            combination.allowCrossSectionPairs = true;
            combination.keepWetPrimaryType2 = true;
            combination.hideDryBush = true;
            combination.allowWetLichenMask1 = true;
            combination.smallFern = detail::P120WetSmallFernPolicy::Canonical;
            combination.reviewLichenFernBush = true;
            result = detail::ConvertP671CompoundRequestedTerrain(body, output, publishedMode,
                options.retainPrimaryHeight, options.retainPrimaryWhenBothExplicit, options.exactTwoLayerWater, project,
                detail::P671CompoundTailPolicy::NoTail, combination);
        }
        if (result.status == Status::Unsupported && options.reviewedUnusedDryFire &&
            wetPlants.allowWetPlants && wetPlants.keepPrimaryType2 && options.retainPrimaryWhenBothExplicit &&
            options.reviewedCrossSectionWetPlants && options.retainWetPrimaryType2WithExplicitRender &&
            options.reviewedDryBushAir) {
            replacedVisualSlot = false;
            auto combination = wetPlants;
            combination.allowCrossSectionPairs = true;
            combination.keepWetPrimaryType2 = true;
            combination.hideDryBush = true;
            combination.reviewUnusedDryFire = true;
            result = detail::ConvertP671CompoundRequestedTerrain(body, output, publishedMode,
                options.retainPrimaryHeight, options.retainPrimaryWhenBothExplicit, options.exactTwoLayerWater, project,
                detail::P671CompoundTailPolicy::NoTail, combination);
        }
        return {result.status, result.status == Status::Converted &&
                    (replacedVisualSlot || result.usedDryBushVisual || result.usedWetSmallFernVisual ||
                     result.usedMixedDryLeafVisual),
                result.usedProtectedCompatibility};
    }

    const bool usePrimaryPilot = options.retainPrimaryHeight && packetId == 174;
    Status checked;
    if (packetId == 58) {
        checked = detail::CheckP120DryDimensionedInlineLeafSnapshot(body);
    } else if (usePrimaryPilot) {
        checked = detail::CheckP120DryLeafSubChunkSnapshot<detail::P671RetainedPrimaryHeightTarget>(body);
    } else {
        checked = detail::CheckP120DryLeafSubChunkSnapshot<detail::P671GroundSubChunkTarget>(body);
    }
    if (checked != Status::Converted) return {checked, false};

    const auto status = packetId == 58 ? detail::ConvertP671LevelChunkWithProjection(body, output, project)
        : usePrimaryPilot ? detail::ConvertP671SubChunkWithProjection<detail::P671RetainedPrimaryHeightTarget>(body, output, project)
                          : detail::ConvertP671SubChunkWithProjection<detail::P671GroundSubChunkTarget>(body, output, project);
    return {status, status == Status::Converted && replacedVisualSlot};
}

} // namespace magicstar::packet_adapters
