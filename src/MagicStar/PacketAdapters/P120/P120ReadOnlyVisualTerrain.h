#pragma once

#include <bit>
#include <cstdint>
#include <optional>
#include <type_traits>

#include "MagicStar/PacketAdapters/P120/P120ReadOnlyPlantTargets.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedNaturalLeaves.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedFlowers.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedDryLowerFern.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedDryAmethyst.h"
#include "MagicStar/PacketAdapters/P120/P120EarlyCompoundTerrain.h"
#include "MagicStar/PacketAdapters/P120/P120UndimensionedReadOnlyLeafTerrain.h"
#include "MagicStar/PacketAdapters/P120/P649ReadOnlyLeafTerrain.h"
#include "MagicStar/PacketAdapters/P120/P662ReadOnlyLeafTerrain.h"
#include "MagicStar/PacketAdapters/P120/P662ReadOnlyShortGrass.h"
#include "MagicStar/PacketAdapters/P120/P662ReadOnlySmallFern.h"

namespace magicstar::packet_adapters {

struct P120ReadOnlyVisualOptions {
    bool leafAir = false;
    bool plants = false;
    bool retainPrimaryHeight = false;
    bool shortGrassAir = false; // Independent 662-only #174 compatibility; not a visual plant claim.
    bool exactNaturalTerrain = false; // Separately reviewed, dry early-family #174 only.
    bool exactFlowers = false; // Separately reviewed, old typed poppy/dandelion, #174 only.
    bool retainPrimaryWhenBothExplicit = false; // Verified old #174 profiles only.
    bool exactTwoLayerWater = false;
    bool reviewedWetAirGround = false; // Six early families only; cannot enable two layers.
    bool hideSmallFern = false; // 662 only, dry single-storage #174 only.
    bool reviewedP662WetAirDirt = false; // 662 only, independently armed inside exact two-layer #174.
    bool exactDryLowerFern = false; // Pinned family/mode only; never infer an upper half.
    bool reviewedWetAirSand = false; // Independently armed inside exact two-layer #174.
    bool reviewedWetAirGrass = false; // Pinned family/mode only; not needed in 662.
    bool exactDryAmethyst = false; // Only the independently pinned 589/594 dry states.
    bool reviewedDryZombieSpawnerTail = false; // Does not arm a read-only experiment or request by itself.
    bool reviewedWetPlants = false;
    bool retainPrimaryType2WithExplicitRender = false;
    bool reviewedEarlyWetPlantVisual = false; // Third flag: 589/594 only, intentionally not exact outlines.
    bool reviewedCrossSectionWetPlants = false;
    bool retainWetPrimaryType2WithExplicitRender = false;
    bool reviewedWetSouthAnvil = false;
    bool reviewedDryBushAir = false;
    bool reviewedWetSmallFernVisual = false;
    bool reviewedWetLichenMask1 = false; // Independent true-water lichen shape in the mixed first reply.
    bool reviewedMixedDryLeafAir = false; // Independent visual-only AIR for five dry leaves under verified overlay AIR.
    bool reviewedEarlyMixedFernVisual = false; // 589/594 canonical ordinal, different outlines.
    bool reviewedP662MixedSmallFernAir = false; // 662 true AIR, not an old fern/atlas claim.
    bool reviewedWetLichenFernBush = false; // Separate complete first requested #174 only.
    bool reviewedUnusedDryFire = false; // Three reviewed zero-reference slots in a genuine first #174.

    [[nodiscard]] constexpr bool compoundEnabled() const {
        return retainPrimaryWhenBothExplicit || exactTwoLayerWater;
    }

    [[nodiscard]] constexpr bool enabled() const { return leafAir || extended(); }
    [[nodiscard]] constexpr bool extended() const {
        return withholdUnprovenSubChunkRefresh() || retainPrimaryHeight;
    }

    [[nodiscard]] constexpr bool withholdUnprovenSubChunkRefresh() const {
        return plants || shortGrassAir || hideSmallFern || exactNaturalTerrain || exactFlowers ||
            exactDryLowerFern || exactDryAmethyst || compoundEnabled();
    }
};

struct P120ReadOnlyVisualProjection {
    P2225ChunkConversionStatus status = P2225ChunkConversionStatus::Unsupported;
    bool replacedVisualSlot = false; // Possible approximation, not a delivery receipt.
    bool usedProtectedExactTerrain = false; // Scoped migration, retained primary or exact wet snapshot.
};

namespace detail {

[[nodiscard]] inline bool P120CheckedHeightRows(const P2225HeightMapView& map) {
    if (map.type != 1 || !map.rows) return false;
    for (const auto row : *map.rows) {
        if (row.size() != 16) return false;
        for (const char octet : row) {
            const auto y = std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(octet));
            if (y < -1 || y > 16) return false;
        }
    }
    return true;
}

template<class StrictTarget>
struct P120RetainedPrimaryHeightTarget : StrictTarget {
    static std::uint32_t RejectionReasons(const P2225SubChunkEntryView& entry,
                                          const NetworkSubChunkView* storage) {
        const auto& primary = entry.maps[0];
        const auto& render = entry.maps[1];
        if (render.type == 0 && !render.rows) return StrictTarget::RejectionReasons(entry, storage);

        const bool canonicalPrimary = P120CheckedHeightRows(primary);
        const bool validIdentical = primary.type == render.type && primary.rows == render.rows &&
            (canonicalPrimary || ((primary.type == 2 || primary.type == 3) && !primary.rows));
        const bool validCopyMarker = canonicalPrimary && render.type == 4 && !render.rows;
        if (!validIdentical && !validCopyMarker) return StrictTarget::RejectionReasons(entry, storage);

        // Keep all other old-format guards. The writer sees the original
        // primary enum and 256 bytes, never a constructed or copied heightmap.
        auto proof = entry;
        proof.maps[1] = {};
        return StrictTarget::RejectionReasons(proof, storage);
    }
};

template<std::uint32_t Protocol, bool Hashes, class ExactMap>
[[nodiscard]] inline P120ReadOnlyVisualProjection ProjectP120OlderVisualSnapshot(
    std::uint32_t id, std::string_view body, std::string& output,
    P120ReadOnlyVisualOptions options, P120UndimensionedChunkForm& form, ExactMap exact) {
    using Status = P2225ChunkConversionStatus;
    if (id != 58U && id != 174U) return {};
    if (id == 58U && !options.leafAir && !options.plants) return {};
    if (body.size() > kP2225ChunkBodyBudget) return {Status::TooLarge, false};

    using Strict = std::conditional_t<Protocol == 662, P662GroundSubChunkTarget, P120UncachedOverworldSubChunkTarget>;
    using Primary = P120RetainedPrimaryHeightTarget<Strict>;
    const bool retainPrimary = options.retainPrimaryHeight && id == 174U;
    bool replacement = false;
    bool usedExactPreview = false;
    const auto project = [&](std::uint32_t source) -> std::optional<std::uint32_t> {
        if (const auto target = exact(source)) return target;
        constexpr P120ReviewedAirContext dry{0, 0, 1, true}; // Proved for the whole original body.
        if constexpr (HasP120ReviewedEarlyNaturalTerrain(Protocol, Hashes)) {
            if (options.exactNaturalTerrain) {
                if (const auto natural = ProjectP2225ReviewedP120EarlyNaturalTerrain(
                        source, Protocol, Hashes, dry, true)) {
                    usedExactPreview = true;
                    return natural;
                }
            }
        }
        if constexpr (HasP120ReviewedFlowers(Protocol, Hashes)) {
            if (options.exactFlowers) {
                if (const auto flower = ProjectP2225ReviewedP120Flowers(source, Protocol, Hashes, dry, true)) {
                    usedExactPreview = true;
                    return flower;
                }
            }
        }
        if constexpr (HasP120ReviewedDryLowerFern(Protocol, Hashes)) {
            if (options.exactDryLowerFern) {
                if (const auto fern = ProjectP2225ReviewedP120DryLowerFern(source, Protocol, Hashes, dry, true)) {
                    usedExactPreview = true;
                    return fern;
                }
            }
        }
        if constexpr (HasP120ReviewedDryAmethyst(Protocol, Hashes)) {
            if (options.exactDryAmethyst) {
                if (const auto amethyst = ProjectP2225ReviewedP120DryAmethyst(source, Protocol, Hashes, dry, true)) {
                    usedExactPreview = true;
                    return amethyst;
                }
            }
        }
        std::optional<std::uint32_t> display;
        if (options.leafAir) display = ProjectP2225ReviewedP120Air(source, Protocol, Hashes, dry);
        if (!display && options.plants) display = ProjectP2225ReviewedP120PlantDisplay(source, Protocol, Hashes, dry);
        if constexpr (Protocol == 662 && Hashes) {
            if (!display && options.shortGrassAir)
                display = ProjectP2225ReviewedP662ShortGrassAir(source, Protocol, Hashes, dry, true);
            if (!display && options.hideSmallFern)
                display = ProjectP2225ReviewedP662SmallFernAir(source, Protocol, Hashes, dry, true);
        }
        replacement |= display.has_value();
        return display;
    };
    if constexpr (HasP120ScopedCompoundTerrain(Protocol, Hashes)) {
        if (id == 174U && options.compoundEnabled()) {
            bool usedExplicit = false;
            const auto validate = [&](const P2225SubChunkEntryView& entry, const NetworkSubChunkView& storage,
                                      bool spawnerCarrier) {
                auto proof = entry;
                if (spawnerCarrier) {
                    const auto& primary = entry.maps[0];
                    const auto& render = entry.maps[1];
                    const bool renderAbsent = render.type == 0 && !render.rows;
                    const bool renderIdentical = render.type <= 3 && render.type == primary.type &&
                                                 render.rows == primary.rows;
                    if ((!renderAbsent && !renderIdentical) ||
                        (primary.rows && !P120CheckedHeightRows(primary)) ||
                        (render.rows && !P120CheckedHeightRows(render))) return false;
                    // An absent or exactly equal second map does not change
                    // the old primary. Copy markers and different explicit
                    // values are never accepted on the carrier.
                    proof.maps[1] = {};
                    return Strict::RejectionReasons(proof, &storage) == 0;
                }
                if (options.retainPrimaryWhenBothExplicit && P120CheckedHeightRows(entry.maps[0]) &&
                    P120CheckedHeightRows(entry.maps[1]) && entry.maps[0].rows != entry.maps[1].rows) {
                    // The checked old renderer receives the original primary.
                    // This only masks the reviewed second map in the proof copy.
                    proof.maps[1] = {};
                    usedExplicit = true;
                }
                return (retainPrimary ? Primary::RejectionReasons(proof, &storage)
                                      : Strict::RejectionReasons(proof, &storage)) == 0;
            };
            auto result = ConvertP120EarlyCompoundTerrain<Protocol, Hashes>(
                body, output, options.exactTwoLayerWater, options.reviewedWetAirGround,
                options.reviewedP662WetAirDirt,
                {.sand = options.reviewedWetAirSand, .grass = options.reviewedWetAirGrass},
                project, validate);
            if (result.status == Status::Unsupported && options.reviewedDryZombieSpawnerTail) {
                replacement = false;
                usedExactPreview = false;
                usedExplicit = false;
                result = ConvertP120EarlyCompoundTerrain<Protocol, Hashes>(
                    body, output, false, false, false, {}, project, validate,
                    P120OlderCompoundTailPolicy::OneReviewedDryZombieSpawner);
            }
            const P120ExactWetPlantOptions wetPlants{
                options.reviewedWetPlants && options.exactTwoLayerWater,
                options.retainPrimaryType2WithExplicitRender,
                options.reviewedEarlyWetPlantVisual};
            if (result.status == Status::Unsupported && wetPlants.enabled()) {
                replacement = false;
                usedExactPreview = false;
                usedExplicit = false;
                result = ConvertP120EarlyCompoundTerrain<Protocol, Hashes>(
                    body, output, options.exactTwoLayerWater, options.reviewedWetAirGround,
                    options.reviewedP662WetAirDirt,
                    {.sand = options.reviewedWetAirSand, .grass = options.reviewedWetAirGrass},
                    project, validate, P120OlderCompoundTailPolicy::NoTail, wetPlants);
            }
            if (result.status == Status::Unsupported && wetPlants.allowWetPlants && wetPlants.keepPrimaryType2 &&
                options.reviewedCrossSectionWetPlants && options.retainWetPrimaryType2WithExplicitRender &&
                options.reviewedWetSouthAnvil) {
                replacement = false;
                usedExactPreview = false;
                usedExplicit = false;
                auto combination = wetPlants;
                combination.allowCrossSectionPairs = true;
                combination.keepWetPrimaryType2 = true;
                combination.allowWetAnvil = true;
                result = ConvertP120EarlyCompoundTerrain<Protocol, Hashes>(
                    body, output, options.exactTwoLayerWater, options.reviewedWetAirGround,
                    options.reviewedP662WetAirDirt,
                    {.sand = options.reviewedWetAirSand, .grass = options.reviewedWetAirGrass},
                    project, validate, P120OlderCompoundTailPolicy::NoTail, combination);
            }
            if (result.status == Status::Unsupported && wetPlants.allowWetPlants && wetPlants.keepPrimaryType2 &&
                options.reviewedCrossSectionWetPlants && options.retainWetPrimaryType2WithExplicitRender &&
                options.reviewedDryBushAir) {
                replacement = false;
                usedExactPreview = false;
                usedExplicit = false;
                auto combination = wetPlants;
                combination.allowCrossSectionPairs = true;
                combination.keepWetPrimaryType2 = true;
                combination.hideDryBush = true;
                result = ConvertP120EarlyCompoundTerrain<Protocol, Hashes>(
                    body, output, options.exactTwoLayerWater, options.reviewedWetAirGround,
                    options.reviewedP662WetAirDirt,
                    {.sand = options.reviewedWetAirSand, .grass = options.reviewedWetAirGrass},
                    project, validate, P120OlderCompoundTailPolicy::NoTail, combination);
            }
            if (result.status == Status::Unsupported && wetPlants.allowWetPlants &&
                options.retainPrimaryWhenBothExplicit && options.reviewedWetSmallFernVisual) {
                replacement = false;
                usedExactPreview = false;
                usedExplicit = false;
                result = ConvertP120EarlyCompoundTerrain<Protocol, Hashes>(
                    body, output, options.exactTwoLayerWater, options.reviewedWetAirGround,
                    options.reviewedP662WetAirDirt,
                    {.sand = options.reviewedWetAirSand, .grass = options.reviewedWetAirGrass},
                    project, validate, P120OlderCompoundTailPolicy::NoTail,
                    {.allowWetPlants = true, .smallFern = P120WetSmallFernPolicy::Canonical});
            }
            if (result.status == Status::Unsupported && wetPlants.allowWetPlants && wetPlants.keepPrimaryType2 &&
                options.reviewedCrossSectionWetPlants && options.retainWetPrimaryType2WithExplicitRender &&
                options.reviewedWetLichenMask1 && options.reviewedMixedDryLeafAir) {
                replacement = false;
                usedExactPreview = false;
                usedExplicit = false;
                auto combination = wetPlants;
                combination.allowCrossSectionPairs = true;
                combination.keepWetPrimaryType2 = true;
                combination.allowWetLichenMask1 = true;
                combination.hideMixedDryLeaf = true;
                result = ConvertP120EarlyCompoundTerrain<Protocol, Hashes>(
                    body, output, options.exactTwoLayerWater, options.reviewedWetAirGround,
                    options.reviewedP662WetAirDirt,
                    {.sand = options.reviewedWetAirSand, .grass = options.reviewedWetAirGrass},
                    project, validate, P120OlderCompoundTailPolicy::NoTail, combination);
            }
            if (result.status == Status::Unsupported && wetPlants.allowWetPlants &&
                options.retainPrimaryWhenBothExplicit) {
                constexpr auto* early = GetP120ReviewedEarlyMixedFernTarget(Protocol, Hashes);
                constexpr auto p662Air = GetP662ReviewedMixedSmallFernAirTarget(Protocol, Hashes);
                const auto fernPolicy =
                    early && wetPlants.visualOnlyEarly && options.reviewedEarlyMixedFernVisual
                        ? P120WetSmallFernPolicy::EarlyOrdinalVisual
                        : p662Air && options.reviewedP662MixedSmallFernAir
                            ? P120WetSmallFernPolicy::P662AirVisual : P120WetSmallFernPolicy::Disabled;
                if (fernPolicy != P120WetSmallFernPolicy::Disabled) {
                    // Do not route through the older visual compound: it must
                    // still require an actual retained type 2. This path has
                    // its own fern, local water pair and distinct (1,1) proof.
                    replacement = false;
                    usedExactPreview = false;
                    usedExplicit = false;
                    const auto parityDry = [&](std::uint32_t source) -> std::optional<std::uint32_t> {
                        const auto mapped = project(source);
                        if constexpr (early != nullptr) {
                            // The compound walker calls this only on complete
                            // one-layer primary storage with verified empty tail.
                            std::optional<std::uint32_t> exactDown;
                            if (source == kP2225ReviewedEarlySmallAmethystDownHash) exactDown = early->smallAmethystDown;
                            if (source == kP2225ReviewedEarlyMediumAmethystDownHash) exactDown = early->mediumAmethystDown;
                            if (exactDown) {
                                if (mapped && mapped != exactDown) return std::nullopt;
                                usedExactPreview = true;
                                return exactDown;
                            }
                        }
                        return mapped;
                    };
                    result = ConvertP120EarlyCompoundTerrain<Protocol, Hashes>(
                        body, output, options.exactTwoLayerWater, options.reviewedWetAirGround,
                        options.reviewedP662WetAirDirt,
                        {.sand = options.reviewedWetAirSand, .grass = options.reviewedWetAirGrass},
                        parityDry, validate, P120OlderCompoundTailPolicy::NoTail,
                        {.allowWetPlants = true, .smallFern = fernPolicy});
                }
            }
            if (result.status == Status::Unsupported && options.reviewedWetLichenFernBush &&
                wetPlants.allowWetPlants && wetPlants.keepPrimaryType2 &&
                options.reviewedCrossSectionWetPlants && options.retainWetPrimaryType2WithExplicitRender &&
                options.reviewedDryBushAir && options.retainPrimaryWhenBothExplicit && options.reviewedWetLichenMask1) {
                const auto fernPolicy = options.reviewedWetSmallFernVisual ? P120WetSmallFernPolicy::Canonical
                    : options.reviewedEarlyMixedFernVisual ? P120WetSmallFernPolicy::EarlyOrdinalVisual
                    : options.reviewedP662MixedSmallFernAir ? P120WetSmallFernPolicy::P662AirVisual
                                                          : P120WetSmallFernPolicy::Disabled;
                if (fernPolicy != P120WetSmallFernPolicy::Disabled) {
                    replacement = false;
                    usedExactPreview = false;
                    usedExplicit = false;
                    auto combination = wetPlants;
                    combination.allowCrossSectionPairs = true;
                    combination.keepWetPrimaryType2 = true;
                    combination.hideDryBush = true;
                    combination.allowWetLichenMask1 = true;
                    combination.smallFern = fernPolicy;
                    combination.reviewLichenFernBush = true;
                    result = ConvertP120EarlyCompoundTerrain<Protocol, Hashes>(
                        body, output, options.exactTwoLayerWater, options.reviewedWetAirGround,
                        options.reviewedP662WetAirDirt,
                        {.sand = options.reviewedWetAirSand, .grass = options.reviewedWetAirGrass},
                        project, validate, P120OlderCompoundTailPolicy::NoTail, combination);
                }
            }
            if (result.status == Status::Unsupported && options.reviewedUnusedDryFire &&
                wetPlants.allowWetPlants && wetPlants.keepPrimaryType2 &&
                options.reviewedCrossSectionWetPlants && options.retainWetPrimaryType2WithExplicitRender &&
                options.reviewedDryBushAir && options.retainPrimaryWhenBothExplicit) {
                replacement = false;
                usedExactPreview = false;
                usedExplicit = false;
                auto combination = wetPlants;
                combination.allowCrossSectionPairs = true;
                combination.keepWetPrimaryType2 = true;
                combination.hideDryBush = true;
                combination.reviewUnusedDryFire = true;
                result = ConvertP120EarlyCompoundTerrain<Protocol, Hashes>(
                    body, output, options.exactTwoLayerWater, options.reviewedWetAirGround,
                    options.reviewedP662WetAirDirt,
                    {.sand = options.reviewedWetAirSand, .grass = options.reviewedWetAirGrass},
                    project, validate, P120OlderCompoundTailPolicy::NoTail, combination, exact);
            }
            const bool converted = result.status == Status::Converted;
            return {result.status, converted &&
                        (replacement || result.usedEarlyVisualWetPlants || result.usedDryBushVisual ||
                         result.usedWetSmallFernVisual || result.usedMixedDryLeafVisual),
                    converted && (usedExactPreview || usedExplicit || result.usedProtectedCompoundTerrain)};
        }
    }

    const auto checked = id == 58U ? CheckP120DryDimensionedInlineLeafSnapshot(body)
        : retainPrimary ? CheckP120DryLeafSubChunkSnapshot<Primary>(body)
                        : CheckP120DryLeafSubChunkSnapshot<Strict>(body);
    if (checked != Status::Converted) return {checked, false};

    const auto writeSection = [&]<class Target>() {
        if constexpr (Protocol == 662) return ConvertP671SubChunkWithProjection<Target>(body, output, project);
        else return ConvertP120UncachedOverworldSubChunk<Target>(body, output, project);
    };
    const auto writeColumn = [&]() {
        if constexpr (Protocol == 662) return ConvertP671LevelChunkWithProjection(body, output, project);
        else if constexpr (Protocol == 649) return ConvertP649LevelChunkWithProjection(body, output, project);
        else return ConvertP120UndimensionedOverworldChunk(body, output, project, &form);
    };
    const auto status = id == 58U ? writeColumn() : retainPrimary
        ? writeSection.template operator()<Primary>() : writeSection.template operator()<Strict>();
    return {status, status == Status::Converted && replacement, status == Status::Converted && usedExactPreview};
}

} // namespace detail

// 589/594/649 publish ordinals; 618/622/630/662 publish hashes in their
// separate StartGame paths. Only 649/662 keep the dimension in #58.
// Inactive, leaf-only, and 671 retain their preexisting projections.
[[nodiscard]] inline P120ReadOnlyVisualProjection ProjectP2225P120ReviewedOlderVisualSnapshot(
    int protocol, std::uint32_t id, std::string_view body, std::string& out,
    P120ShortPreviewPalette mode, P120ReadOnlyVisualOptions options,
    P120UndimensionedChunkForm* publishedForm = nullptr) {
    // This experiment affects only #174 exact hash-mode 662; neither an
    // inline column nor any similarly numbered legacy family can use it.
    options.shortGrassAir = options.shortGrassAir && protocol == 662 && id == 174U &&
        mode == P120ShortPreviewPalette::StateHashes;
    options.plants = options.plants && HasP120ReviewedPlantTarget(
        static_cast<std::uint32_t>(protocol), mode == P120ShortPreviewPalette::StateHashes);
    options.exactNaturalTerrain = options.exactNaturalTerrain && id == 174U &&
        (mode == P120ShortPreviewPalette::StateHashes || mode == P120ShortPreviewPalette::PaletteOrdinals) &&
        HasP120ReviewedEarlyNaturalTerrain(static_cast<std::uint32_t>(protocol),
            mode == P120ShortPreviewPalette::StateHashes);
    options.exactFlowers = options.exactFlowers && id == 174U &&
        (mode == P120ShortPreviewPalette::StateHashes || mode == P120ShortPreviewPalette::PaletteOrdinals) &&
        HasP120ReviewedFlowers(static_cast<std::uint32_t>(protocol), mode == P120ShortPreviewPalette::StateHashes);
    const bool eligibleCompound = id == 174U &&
        (mode == P120ShortPreviewPalette::StateHashes || mode == P120ShortPreviewPalette::PaletteOrdinals) &&
        detail::HasP120ScopedCompoundTerrain(static_cast<std::uint32_t>(protocol), mode == P120ShortPreviewPalette::StateHashes);
    options.retainPrimaryWhenBothExplicit &= eligibleCompound;
    options.exactTwoLayerWater &= eligibleCompound;
    options.reviewedWetAirGround = options.reviewedWetAirGround && options.exactTwoLayerWater &&
        HasP120ReviewedWaterOverlay(static_cast<std::uint32_t>(protocol), mode == P120ShortPreviewPalette::StateHashes);
    options.hideSmallFern = options.hideSmallFern && protocol == 662 && id == 174U &&
        mode == P120ShortPreviewPalette::StateHashes;
    options.reviewedP662WetAirDirt = options.reviewedP662WetAirDirt && options.exactTwoLayerWater &&
        protocol == 662 && id == 174U && mode == P120ShortPreviewPalette::StateHashes;
    const auto profile = static_cast<std::uint32_t>(protocol);
    const bool stateHashes = mode == P120ShortPreviewPalette::StateHashes;
    options.exactDryLowerFern = options.exactDryLowerFern && id == 174U &&
        (stateHashes || mode == P120ShortPreviewPalette::PaletteOrdinals) &&
        HasP120ReviewedDryLowerFern(profile, stateHashes);
    options.reviewedWetAirSand = options.reviewedWetAirSand && options.exactTwoLayerWater &&
        HasP120ReviewedOverlayDrySand(profile, stateHashes);
    options.reviewedWetAirGrass = options.reviewedWetAirGrass && options.exactTwoLayerWater &&
        HasP120ReviewedOverlayDryGrass(profile, stateHashes);
    options.exactDryAmethyst = options.exactDryAmethyst && id == 174U &&
        mode == P120ShortPreviewPalette::PaletteOrdinals && HasP120ReviewedDryAmethyst(profile, stateHashes);
    options.reviewedDryZombieSpawnerTail = options.reviewedDryZombieSpawnerTail && eligibleCompound &&
        options.compoundEnabled() && HasP120ReviewedZombieSpawner(profile, stateHashes);
    const bool eligibleExactWetPlants = eligibleCompound && options.compoundEnabled() &&
        HasP120ReviewedWetPlantTarget(profile, stateHashes);
    const bool eligibleEarlyWetVisual = options.reviewedEarlyWetPlantVisual && eligibleCompound &&
        options.compoundEnabled() && options.exactTwoLayerWater && options.reviewedWetPlants &&
        options.retainPrimaryType2WithExplicitRender && mode == P120ShortPreviewPalette::PaletteOrdinals &&
        detail::P120EarlyReadOnlyWetPlantVisualTarget(profile, stateHashes);
    const bool eligibleWetPlants = eligibleExactWetPlants || eligibleEarlyWetVisual;
    options.reviewedWetPlants = options.reviewedWetPlants && eligibleWetPlants && options.exactTwoLayerWater;
    options.retainPrimaryType2WithExplicitRender &= eligibleWetPlants;
    options.reviewedEarlyWetPlantVisual = eligibleEarlyWetVisual;
    const bool eligibleWetCombination = eligibleWetPlants && options.reviewedWetPlants &&
        options.retainPrimaryType2WithExplicitRender;
    options.reviewedCrossSectionWetPlants &= eligibleWetCombination;
    options.retainWetPrimaryType2WithExplicitRender &= eligibleWetCombination;
    options.reviewedWetSouthAnvil &= eligibleWetCombination && HasP120ReviewedWetAnvilTarget(profile, stateHashes);
    options.reviewedDryBushAir &= eligibleWetCombination && GetP120ReviewedAirNetworkId(profile, stateHashes).has_value();
    options.reviewedWetSmallFernVisual &= eligibleExactWetPlants && options.reviewedWetPlants &&
        options.retainPrimaryWhenBothExplicit && detail::P120ReviewedWetSmallFernTarget(profile, stateHashes).has_value();
    options.reviewedWetLichenMask1 &= eligibleWetCombination && HasP120ReviewedWetLichenMask1Target(profile, stateHashes);
    options.reviewedMixedDryLeafAir &= eligibleWetCombination && GetP120ReviewedAirNetworkId(profile, stateHashes).has_value();
    options.reviewedEarlyMixedFernVisual &= eligibleEarlyWetVisual && options.reviewedWetPlants &&
        options.retainPrimaryWhenBothExplicit && HasP120ReviewedEarlyMixedFernTarget(profile, stateHashes);
    options.reviewedP662MixedSmallFernAir &= eligibleExactWetPlants && options.reviewedWetPlants &&
        options.retainPrimaryWhenBothExplicit && GetP662ReviewedMixedSmallFernAirTarget(profile, stateHashes).has_value();
    options.reviewedWetLichenFernBush &= eligibleWetCombination && options.reviewedCrossSectionWetPlants &&
        options.retainWetPrimaryType2WithExplicitRender && options.reviewedDryBushAir && options.reviewedWetLichenMask1 &&
        detail::P120WetLichenFacesFor(profile, stateHashes) &&
        (options.reviewedWetSmallFernVisual || options.reviewedEarlyMixedFernVisual || options.reviewedP662MixedSmallFernAir);
    options.reviewedUnusedDryFire &= eligibleWetCombination && options.reviewedCrossSectionWetPlants &&
        options.retainWetPrimaryType2WithExplicitRender && options.reviewedDryBushAir &&
        options.retainPrimaryWhenBothExplicit && detail::P120WetLichenFacesFor(profile, stateHashes);
    if (!options.enabled()) return {};
    P120UndimensionedChunkForm ignoredForm = P120UndimensionedChunkForm::Inline;
    auto& form = publishedForm ? *publishedForm : ignoredForm;
    const bool hashes = mode == P120ShortPreviewPalette::StateHashes;
    const bool ordinals = mode == P120ShortPreviewPalette::PaletteOrdinals;
    if (!options.extended()) {
        P120ReadOnlyLeafProjection old;
        if (protocol == 649 && ordinals)
            old = ProjectP2225P649ReadOnlyLeafSnapshot(id, body, out, P649TerrainNetworkIds::PaletteOrdinals);
        else if (protocol == 662 && hashes)
            old = ProjectP2225P662ReadOnlyLeafSnapshot(id, body, out, P662OrdinaryGroundNetworkIds::StateHashes);
        else
            old = ProjectP2225P120UndimensionedReadOnlyLeafSnapshot(protocol, id, body, out, mode, form);
        return {old.status, old.replacedLeafSlot};
    }
    switch (protocol) {
    case 589:
        if (!ordinals) break;
        return detail::ProjectP120OlderVisualSnapshot<589, false>(id, body, out, options, form,
            [](auto source) { return ProjectP2225TerrainToP589WithOrdinaryGround(source, P589TerrainNetworkIds::PaletteOrdinals); });
    case 594:
        if (!ordinals) break;
        return detail::ProjectP120OlderVisualSnapshot<594, false>(id, body, out, options, form,
            [](auto source) { return ProjectP2225TerrainToP594WithOrdinaryGround(source, P594TerrainNetworkIds::PaletteOrdinals); });
    case 618:
        if (!hashes) break;
        return detail::ProjectP120OlderVisualSnapshot<618, true>(id, body, out, options, form,
            [](auto source) { return ProjectP2225TerrainToP618WithOrdinaryGround(source, P618TerrainNetworkIds::StateHashes); });
    case 622:
        if (!hashes) break;
        return detail::ProjectP120OlderVisualSnapshot<622, true>(id, body, out, options, form,
            [](auto source) { return ProjectP2225TerrainToP622WithOrdinaryGround(source, P622TerrainNetworkIds::StateHashes); });
    case 630:
        if (!hashes) break;
        return detail::ProjectP120OlderVisualSnapshot<630, true>(id, body, out, options, form,
            [](auto source) { return ProjectP2225TerrainToP630WithOrdinaryGround(source, P630TerrainNetworkIds::StateHashes); });
    case 649:
        if (!ordinals) break;
        return detail::ProjectP120OlderVisualSnapshot<649, false>(id, body, out, options, form,
            [](auto source) { return ProjectP2225TerrainToP649WithOrdinaryGround(source, P649TerrainNetworkIds::PaletteOrdinals); });
    case 662:
        if (!hashes) break;
        return detail::ProjectP120OlderVisualSnapshot<662, true>(id, body, out, options, form,
            [](auto source) { return ProjectP2225TerrainToP662WithOrdinaryGround(source, P662OrdinaryGroundNetworkIds::StateHashes); });
    default: break;
    }
    return {};
}

} // namespace magicstar::packet_adapters
