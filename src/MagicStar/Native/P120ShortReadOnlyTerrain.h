#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/Native/DiagnosticEnvironment.h"
#include "MagicStar/Native/P120SpawnTerrainWitness.h"
#include "MagicStar/PacketAdapters/P120/P120ReadOnlyVisualTerrain.h"

namespace magicstar::native {

// Options are immutable for each exact family once first used. The native
// caller still arms its own record only after the authenticated Overworld
// StartGame pair was submitted in that family's actual registry mode.
[[nodiscard]] inline packet_adapters::P120ReadOnlyVisualOptions P120ReadOnlyVisualsRequested(int protocol) noexcept {
    struct LowerFernAndOverlayGroundSettings {
        const char* dryLowerFern;
        const char* overlayAirSand;
        const char* overlayAirGrass;
        const char* dryAmethyst;
        const char* dryZombieSpawnerTail;
        const char* wetPlants;
        const char* primaryType2;
        const char* earlyWetPlantVisual;
        const char* crossSectionWetPlants;
        const char* wetPrimaryType2;
        const char* wetSouthAnvil;
        const char* dryBushAir;
        const char* wetSmallFernVisual;
        const char* wetLichenMask1;
        const char* mixedDryLeafAir;
        const char* mixedSmallFern;
        const char* wetLichenFernBush;
        const char* unusedDryFire;
    };
    const auto read = [](std::uint32_t p, bool hashes, const char* leaf, const char* plants, const char* height,
                         const char* familySpecific, const char* flowers,
                         const char* explicitRender, const char* exactWater,
                         const char* reviewedAirGround, const char* smallFern = nullptr,
                         const char* p662AirDirt = nullptr, LowerFernAndOverlayGroundSettings additional = {}) {
        const bool extraRequested = familySpecific && DiagnosticRequested(familySpecific);
        const bool compound = packet_adapters::detail::HasP120ScopedCompoundTerrain(p, hashes);
        const bool water = compound && DiagnosticRequested(exactWater);
        const bool explicitPrimary = compound && DiagnosticRequested(explicitRender);
        const auto requested = [](const char* setting) { return setting && DiagnosticRequested(setting); };
        const bool earlyWetVisual = requested(additional.earlyWetPlantVisual) &&
            packet_adapters::detail::P120EarlyReadOnlyWetPlantVisualTarget(p, hashes);
        const bool wetPlantProfile = packet_adapters::HasP120ReviewedWetPlantTarget(p, hashes) || earlyWetVisual;
        return packet_adapters::P120ReadOnlyVisualOptions{
            .leafAir = DiagnosticRequested(leaf),
            .plants = packet_adapters::HasP120ReviewedPlantTarget(p, hashes) && DiagnosticRequested(plants),
            .retainPrimaryHeight = DiagnosticRequested(height),
            .shortGrassAir = extraRequested && p == 662U,
            .exactNaturalTerrain = extraRequested && packet_adapters::HasP120ReviewedEarlyNaturalTerrain(p, hashes),
            .exactFlowers = packet_adapters::HasP120ReviewedFlowers(p, hashes) && DiagnosticRequested(flowers),
            .retainPrimaryWhenBothExplicit = explicitPrimary,
            .exactTwoLayerWater = water,
            .reviewedWetAirGround = water && reviewedAirGround &&
                packet_adapters::HasP120ReviewedWaterOverlay(p, hashes) && DiagnosticRequested(reviewedAirGround),
            .hideSmallFern = p == 662U && hashes && smallFern && DiagnosticRequested(smallFern),
            .reviewedP662WetAirDirt = p == 662U && hashes && water && requested(p662AirDirt),
            .exactDryLowerFern = packet_adapters::HasP120ReviewedDryLowerFern(p, hashes) &&
                requested(additional.dryLowerFern),
            .reviewedWetAirSand = water && packet_adapters::HasP120ReviewedOverlayDrySand(p, hashes) &&
                requested(additional.overlayAirSand),
            .reviewedWetAirGrass = water && packet_adapters::HasP120ReviewedOverlayDryGrass(p, hashes) &&
                requested(additional.overlayAirGrass),
            .exactDryAmethyst = packet_adapters::HasP120ReviewedDryAmethyst(p, hashes) &&
                requested(additional.dryAmethyst),
            .reviewedDryZombieSpawnerTail = (explicitPrimary || water) &&
                packet_adapters::HasP120ReviewedZombieSpawner(p, hashes) && requested(additional.dryZombieSpawnerTail),
            .reviewedWetPlants = water && wetPlantProfile && requested(additional.wetPlants),
            .retainPrimaryType2WithExplicitRender = (explicitPrimary || water) &&
                wetPlantProfile && requested(additional.primaryType2),
            .reviewedEarlyWetPlantVisual = earlyWetVisual,
            .reviewedCrossSectionWetPlants = water && wetPlantProfile && requested(additional.crossSectionWetPlants),
            .retainWetPrimaryType2WithExplicitRender = water && wetPlantProfile && requested(additional.wetPrimaryType2),
            .reviewedWetSouthAnvil = water && wetPlantProfile && packet_adapters::HasP120ReviewedWetAnvilTarget(p, hashes) &&
                requested(additional.wetSouthAnvil),
            .reviewedDryBushAir = water && wetPlantProfile && requested(additional.dryBushAir),
            .reviewedWetSmallFernVisual = water && explicitPrimary && requested(additional.wetSmallFernVisual) &&
                packet_adapters::detail::P120ReviewedWetSmallFernTarget(p, hashes).has_value(),
            .reviewedWetLichenMask1 = water && wetPlantProfile &&
                packet_adapters::HasP120ReviewedWetLichenMask1Target(p, hashes) && requested(additional.wetLichenMask1),
            .reviewedMixedDryLeafAir = water && wetPlantProfile &&
                packet_adapters::GetP120ReviewedAirNetworkId(p, hashes).has_value() && requested(additional.mixedDryLeafAir),
            .reviewedEarlyMixedFernVisual = water && earlyWetVisual && explicitPrimary &&
                packet_adapters::HasP120ReviewedEarlyMixedFernTarget(p, hashes) && requested(additional.mixedSmallFern),
            .reviewedP662MixedSmallFernAir = water && explicitPrimary &&
                packet_adapters::GetP662ReviewedMixedSmallFernAirTarget(p, hashes).has_value() &&
                requested(additional.mixedSmallFern),
            .reviewedWetLichenFernBush = water && wetPlantProfile && explicitPrimary &&
                packet_adapters::detail::P120WetLichenFacesFor(p, hashes) && requested(additional.wetLichenFernBush),
            .reviewedUnusedDryFire = water && wetPlantProfile && explicitPrimary &&
                packet_adapters::detail::P120WetLichenFacesFor(p, hashes) && requested(additional.unusedDryFire)};
    };
    switch (protocol) {
    case 589: {
        static const auto options = read(589, false,
            "MAGICSTAR_P589_REVIEWED_LEAF_VISUAL_AIR",
            "MAGICSTAR_P589_REVIEWED_PLANT_VISUAL", "MAGICSTAR_P589_KEEP_PRIMARY_HEIGHTMAP",
            "MAGICSTAR_P589_REVIEWED_NATURAL_TERRAIN", "MAGICSTAR_P589_REVIEWED_EXACT_FLOWERS",
            "MAGICSTAR_P589_KEEP_PRIMARY_WITH_EXPLICIT_RENDER", "MAGICSTAR_P589_REVIEWED_EXACT_WATER_OVERLAY",
            "MAGICSTAR_P589_REVIEWED_OVERLAY_AIR_GROUND", nullptr, nullptr,
            {.dryLowerFern = "MAGICSTAR_P589_REVIEWED_DRY_LOWER_FERN",
             .overlayAirSand = "MAGICSTAR_P589_REVIEWED_OVERLAY_AIR_SAND",
             .overlayAirGrass = "MAGICSTAR_P589_REVIEWED_OVERLAY_AIR_GRASS",
             .dryAmethyst = "MAGICSTAR_P589_REVIEWED_DRY_AMETHYST",
             .dryZombieSpawnerTail = "MAGICSTAR_P589_REVIEWED_DRY_ZOMBIE_SPAWNER_TAIL",
             .wetPlants = "MAGICSTAR_P589_REVIEWED_EXACT_WET_PLANTS",
             .primaryType2 = "MAGICSTAR_P589_KEEP_TYPE2_PRIMARY_WITH_EXPLICIT_RENDER",
             .earlyWetPlantVisual = "MAGICSTAR_P589_REVIEWED_WET_PLANTS_VISUAL_ONLY",
             .crossSectionWetPlants = "MAGICSTAR_P589_REVIEWED_CROSS_SECTION_WET_PLANTS",
             .wetPrimaryType2 = "MAGICSTAR_P589_KEEP_WET_TYPE2_PRIMARY_WITH_EXPLICIT_RENDER",
             .wetSouthAnvil = "MAGICSTAR_P589_REVIEWED_WET_SOUTH_ANVIL",
             .dryBushAir = "MAGICSTAR_P589_REVIEWED_DRY_BUSH_AIR",
             .wetLichenMask1 = "MAGICSTAR_P589_REVIEWED_WET_LICHEN_MASK1",
             .mixedDryLeafAir = "MAGICSTAR_P589_REVIEWED_MIXED_DRY_LEAF_AIR",
             .mixedSmallFern = "MAGICSTAR_P589_REVIEWED_MIXED_SMALL_FERN_VISUAL",
             .wetLichenFernBush = "MAGICSTAR_P589_REVIEWED_WET_LICHEN_FERN_BUSH",
             .unusedDryFire = "MAGICSTAR_P589_REVIEWED_UNUSED_DRY_FIRE"});
        return options;
    }
    case 594: {
        static const auto options = read(594, false,
            "MAGICSTAR_P594_REVIEWED_LEAF_VISUAL_AIR",
            "MAGICSTAR_P594_REVIEWED_PLANT_VISUAL", "MAGICSTAR_P594_KEEP_PRIMARY_HEIGHTMAP",
            "MAGICSTAR_P594_REVIEWED_NATURAL_TERRAIN", "MAGICSTAR_P594_REVIEWED_EXACT_FLOWERS",
            "MAGICSTAR_P594_KEEP_PRIMARY_WITH_EXPLICIT_RENDER", "MAGICSTAR_P594_REVIEWED_EXACT_WATER_OVERLAY",
            "MAGICSTAR_P594_REVIEWED_OVERLAY_AIR_GROUND", nullptr, nullptr,
            {.dryLowerFern = "MAGICSTAR_P594_REVIEWED_DRY_LOWER_FERN",
             .overlayAirSand = "MAGICSTAR_P594_REVIEWED_OVERLAY_AIR_SAND",
             .overlayAirGrass = "MAGICSTAR_P594_REVIEWED_OVERLAY_AIR_GRASS",
             .dryAmethyst = "MAGICSTAR_P594_REVIEWED_DRY_AMETHYST",
             .dryZombieSpawnerTail = "MAGICSTAR_P594_REVIEWED_DRY_ZOMBIE_SPAWNER_TAIL",
             .wetPlants = "MAGICSTAR_P594_REVIEWED_EXACT_WET_PLANTS",
             .primaryType2 = "MAGICSTAR_P594_KEEP_TYPE2_PRIMARY_WITH_EXPLICIT_RENDER",
             .earlyWetPlantVisual = "MAGICSTAR_P594_REVIEWED_WET_PLANTS_VISUAL_ONLY",
             .crossSectionWetPlants = "MAGICSTAR_P594_REVIEWED_CROSS_SECTION_WET_PLANTS",
             .wetPrimaryType2 = "MAGICSTAR_P594_KEEP_WET_TYPE2_PRIMARY_WITH_EXPLICIT_RENDER",
             .wetSouthAnvil = "MAGICSTAR_P594_REVIEWED_WET_SOUTH_ANVIL",
             .dryBushAir = "MAGICSTAR_P594_REVIEWED_DRY_BUSH_AIR",
             .wetLichenMask1 = "MAGICSTAR_P594_REVIEWED_WET_LICHEN_MASK1",
             .mixedDryLeafAir = "MAGICSTAR_P594_REVIEWED_MIXED_DRY_LEAF_AIR",
             .mixedSmallFern = "MAGICSTAR_P594_REVIEWED_MIXED_SMALL_FERN_VISUAL",
             .wetLichenFernBush = "MAGICSTAR_P594_REVIEWED_WET_LICHEN_FERN_BUSH",
             .unusedDryFire = "MAGICSTAR_P594_REVIEWED_UNUSED_DRY_FIRE"});
        return options;
    }
    case 618: {
        static const auto options = read(618, true,
            "MAGICSTAR_P618_REVIEWED_LEAF_VISUAL_AIR",
            "MAGICSTAR_P618_REVIEWED_PLANT_VISUAL", "MAGICSTAR_P618_KEEP_PRIMARY_HEIGHTMAP",
            "MAGICSTAR_P618_REVIEWED_NATURAL_TERRAIN", "MAGICSTAR_P618_REVIEWED_EXACT_FLOWERS",
            "MAGICSTAR_P618_KEEP_PRIMARY_WITH_EXPLICIT_RENDER", "MAGICSTAR_P618_REVIEWED_EXACT_WATER_OVERLAY",
            "MAGICSTAR_P618_REVIEWED_OVERLAY_AIR_GROUND", nullptr, nullptr,
            {.dryLowerFern = "MAGICSTAR_P618_REVIEWED_DRY_LOWER_FERN",
             .overlayAirSand = "MAGICSTAR_P618_REVIEWED_OVERLAY_AIR_SAND",
             .overlayAirGrass = "MAGICSTAR_P618_REVIEWED_OVERLAY_AIR_GRASS",
             .dryZombieSpawnerTail = "MAGICSTAR_P618_REVIEWED_DRY_ZOMBIE_SPAWNER_TAIL",
             .wetPlants = "MAGICSTAR_P618_REVIEWED_EXACT_WET_PLANTS",
             .primaryType2 = "MAGICSTAR_P618_KEEP_TYPE2_PRIMARY_WITH_EXPLICIT_RENDER",
             .crossSectionWetPlants = "MAGICSTAR_P618_REVIEWED_CROSS_SECTION_WET_PLANTS",
             .wetPrimaryType2 = "MAGICSTAR_P618_KEEP_WET_TYPE2_PRIMARY_WITH_EXPLICIT_RENDER",
             .wetSouthAnvil = "MAGICSTAR_P618_REVIEWED_WET_SOUTH_ANVIL",
             .dryBushAir = "MAGICSTAR_P618_REVIEWED_DRY_BUSH_AIR",
             .wetSmallFernVisual = "MAGICSTAR_P618_REVIEWED_WET_SMALL_FERN_VISUAL",
             .wetLichenMask1 = "MAGICSTAR_P618_REVIEWED_WET_LICHEN_MASK1",
             .mixedDryLeafAir = "MAGICSTAR_P618_REVIEWED_MIXED_DRY_LEAF_AIR",
             .wetLichenFernBush = "MAGICSTAR_P618_REVIEWED_WET_LICHEN_FERN_BUSH",
             .unusedDryFire = "MAGICSTAR_P618_REVIEWED_UNUSED_DRY_FIRE"});
        return options;
    }
    case 622: {
        static const auto options = read(622, true,
            "MAGICSTAR_P622_REVIEWED_LEAF_VISUAL_AIR",
            "MAGICSTAR_P622_REVIEWED_PLANT_VISUAL", "MAGICSTAR_P622_KEEP_PRIMARY_HEIGHTMAP",
            "MAGICSTAR_P622_REVIEWED_NATURAL_TERRAIN", "MAGICSTAR_P622_REVIEWED_EXACT_FLOWERS",
            "MAGICSTAR_P622_KEEP_PRIMARY_WITH_EXPLICIT_RENDER", "MAGICSTAR_P622_REVIEWED_EXACT_WATER_OVERLAY",
            "MAGICSTAR_P622_REVIEWED_OVERLAY_AIR_GROUND", nullptr, nullptr,
            {.dryLowerFern = "MAGICSTAR_P622_REVIEWED_DRY_LOWER_FERN",
             .overlayAirSand = "MAGICSTAR_P622_REVIEWED_OVERLAY_AIR_SAND",
             .overlayAirGrass = "MAGICSTAR_P622_REVIEWED_OVERLAY_AIR_GRASS",
             .dryZombieSpawnerTail = "MAGICSTAR_P622_REVIEWED_DRY_ZOMBIE_SPAWNER_TAIL",
             .wetPlants = "MAGICSTAR_P622_REVIEWED_EXACT_WET_PLANTS",
             .primaryType2 = "MAGICSTAR_P622_KEEP_TYPE2_PRIMARY_WITH_EXPLICIT_RENDER",
             .crossSectionWetPlants = "MAGICSTAR_P622_REVIEWED_CROSS_SECTION_WET_PLANTS",
             .wetPrimaryType2 = "MAGICSTAR_P622_KEEP_WET_TYPE2_PRIMARY_WITH_EXPLICIT_RENDER",
             .wetSouthAnvil = "MAGICSTAR_P622_REVIEWED_WET_SOUTH_ANVIL",
             .dryBushAir = "MAGICSTAR_P622_REVIEWED_DRY_BUSH_AIR",
             .wetSmallFernVisual = "MAGICSTAR_P622_REVIEWED_WET_SMALL_FERN_VISUAL",
             .wetLichenMask1 = "MAGICSTAR_P622_REVIEWED_WET_LICHEN_MASK1",
             .mixedDryLeafAir = "MAGICSTAR_P622_REVIEWED_MIXED_DRY_LEAF_AIR",
             .wetLichenFernBush = "MAGICSTAR_P622_REVIEWED_WET_LICHEN_FERN_BUSH",
             .unusedDryFire = "MAGICSTAR_P622_REVIEWED_UNUSED_DRY_FIRE"});
        return options;
    }
    case 630: {
        static const auto options = read(630, true,
            "MAGICSTAR_P630_REVIEWED_LEAF_VISUAL_AIR",
            "MAGICSTAR_P630_REVIEWED_PLANT_VISUAL", "MAGICSTAR_P630_KEEP_PRIMARY_HEIGHTMAP",
            "MAGICSTAR_P630_REVIEWED_NATURAL_TERRAIN", "MAGICSTAR_P630_REVIEWED_EXACT_FLOWERS",
            "MAGICSTAR_P630_KEEP_PRIMARY_WITH_EXPLICIT_RENDER", "MAGICSTAR_P630_REVIEWED_EXACT_WATER_OVERLAY",
            "MAGICSTAR_P630_REVIEWED_OVERLAY_AIR_GROUND", nullptr, nullptr,
            {.dryLowerFern = "MAGICSTAR_P630_REVIEWED_DRY_LOWER_FERN",
             .overlayAirSand = "MAGICSTAR_P630_REVIEWED_OVERLAY_AIR_SAND",
             .overlayAirGrass = "MAGICSTAR_P630_REVIEWED_OVERLAY_AIR_GRASS",
             .dryZombieSpawnerTail = "MAGICSTAR_P630_REVIEWED_DRY_ZOMBIE_SPAWNER_TAIL",
             .wetPlants = "MAGICSTAR_P630_REVIEWED_EXACT_WET_PLANTS",
             .primaryType2 = "MAGICSTAR_P630_KEEP_TYPE2_PRIMARY_WITH_EXPLICIT_RENDER",
             .crossSectionWetPlants = "MAGICSTAR_P630_REVIEWED_CROSS_SECTION_WET_PLANTS",
             .wetPrimaryType2 = "MAGICSTAR_P630_KEEP_WET_TYPE2_PRIMARY_WITH_EXPLICIT_RENDER",
             .wetSouthAnvil = "MAGICSTAR_P630_REVIEWED_WET_SOUTH_ANVIL",
             .dryBushAir = "MAGICSTAR_P630_REVIEWED_DRY_BUSH_AIR",
             .wetSmallFernVisual = "MAGICSTAR_P630_REVIEWED_WET_SMALL_FERN_VISUAL",
             .wetLichenMask1 = "MAGICSTAR_P630_REVIEWED_WET_LICHEN_MASK1",
             .mixedDryLeafAir = "MAGICSTAR_P630_REVIEWED_MIXED_DRY_LEAF_AIR",
             .wetLichenFernBush = "MAGICSTAR_P630_REVIEWED_WET_LICHEN_FERN_BUSH",
             .unusedDryFire = "MAGICSTAR_P630_REVIEWED_UNUSED_DRY_FIRE"});
        return options;
    }
    case 649: {
        static const auto options = read(649, false,
            "MAGICSTAR_P649_REVIEWED_LEAF_VISUAL_AIR",
            "MAGICSTAR_P649_REVIEWED_PLANT_VISUAL", "MAGICSTAR_P649_KEEP_PRIMARY_HEIGHTMAP",
            "MAGICSTAR_P649_REVIEWED_NATURAL_TERRAIN", "MAGICSTAR_P649_REVIEWED_EXACT_FLOWERS",
            "MAGICSTAR_P649_KEEP_PRIMARY_WITH_EXPLICIT_RENDER", "MAGICSTAR_P649_REVIEWED_EXACT_WATER_OVERLAY",
            "MAGICSTAR_P649_REVIEWED_OVERLAY_AIR_GROUND", nullptr, nullptr,
            {.dryLowerFern = "MAGICSTAR_P649_REVIEWED_DRY_LOWER_FERN",
             .overlayAirSand = "MAGICSTAR_P649_REVIEWED_OVERLAY_AIR_SAND",
             .overlayAirGrass = "MAGICSTAR_P649_REVIEWED_OVERLAY_AIR_GRASS",
             .dryZombieSpawnerTail = "MAGICSTAR_P649_REVIEWED_DRY_ZOMBIE_SPAWNER_TAIL",
             .wetPlants = "MAGICSTAR_P649_REVIEWED_EXACT_WET_PLANTS",
             .primaryType2 = "MAGICSTAR_P649_KEEP_TYPE2_PRIMARY_WITH_EXPLICIT_RENDER",
             .crossSectionWetPlants = "MAGICSTAR_P649_REVIEWED_CROSS_SECTION_WET_PLANTS",
             .wetPrimaryType2 = "MAGICSTAR_P649_KEEP_WET_TYPE2_PRIMARY_WITH_EXPLICIT_RENDER",
             .wetSouthAnvil = "MAGICSTAR_P649_REVIEWED_WET_SOUTH_ANVIL",
             .dryBushAir = "MAGICSTAR_P649_REVIEWED_DRY_BUSH_AIR",
             .wetSmallFernVisual = "MAGICSTAR_P649_REVIEWED_WET_SMALL_FERN_VISUAL",
             .wetLichenMask1 = "MAGICSTAR_P649_REVIEWED_WET_LICHEN_MASK1",
             .mixedDryLeafAir = "MAGICSTAR_P649_REVIEWED_MIXED_DRY_LEAF_AIR",
             .wetLichenFernBush = "MAGICSTAR_P649_REVIEWED_WET_LICHEN_FERN_BUSH",
             .unusedDryFire = "MAGICSTAR_P649_REVIEWED_UNUSED_DRY_FIRE"});
        return options;
    }
    case 662: {
        static const auto options = read(662, true,
            "MAGICSTAR_P662_REVIEWED_LEAF_VISUAL_AIR",
            "MAGICSTAR_P662_REVIEWED_PLANT_VISUAL", "MAGICSTAR_P662_KEEP_PRIMARY_HEIGHTMAP",
            "MAGICSTAR_P662_REVIEWED_SHORT_GRASS_AIR", "MAGICSTAR_P662_REVIEWED_EXACT_FLOWERS",
            "MAGICSTAR_P662_KEEP_PRIMARY_WITH_EXPLICIT_RENDER", "MAGICSTAR_P662_REVIEWED_EXACT_WATER_OVERLAY",
            nullptr, "MAGICSTAR_P662_REVIEWED_SMALL_FERN_AIR",
            "MAGICSTAR_P662_REVIEWED_OVERLAY_AIR_DIRT",
            {.dryLowerFern = "MAGICSTAR_P662_REVIEWED_DRY_LOWER_FERN",
             .overlayAirSand = "MAGICSTAR_P662_REVIEWED_OVERLAY_AIR_SAND",
             .dryZombieSpawnerTail = "MAGICSTAR_P662_REVIEWED_DRY_ZOMBIE_SPAWNER_TAIL",
             .wetPlants = "MAGICSTAR_P662_REVIEWED_EXACT_WET_PLANTS",
             .primaryType2 = "MAGICSTAR_P662_KEEP_TYPE2_PRIMARY_WITH_EXPLICIT_RENDER",
             .crossSectionWetPlants = "MAGICSTAR_P662_REVIEWED_CROSS_SECTION_WET_PLANTS",
             .wetPrimaryType2 = "MAGICSTAR_P662_KEEP_WET_TYPE2_PRIMARY_WITH_EXPLICIT_RENDER",
             .wetSouthAnvil = "MAGICSTAR_P662_REVIEWED_WET_SOUTH_ANVIL",
             .dryBushAir = "MAGICSTAR_P662_REVIEWED_DRY_BUSH_AIR",
             .wetLichenMask1 = "MAGICSTAR_P662_REVIEWED_WET_LICHEN_MASK1",
             .mixedDryLeafAir = "MAGICSTAR_P662_REVIEWED_MIXED_DRY_LEAF_AIR",
             .mixedSmallFern = "MAGICSTAR_P662_REVIEWED_MIXED_SMALL_FERN_AIR",
             .wetLichenFernBush = "MAGICSTAR_P662_REVIEWED_WET_LICHEN_FERN_BUSH",
             .unusedDryFire = "MAGICSTAR_P662_REVIEWED_UNUSED_DRY_FIRE"});
        return options;
    }
    default: return {};
    }
}

template<class Lookup>
[[nodiscard]] bool WithholdP120ShortLeafPreview(
    bool requested, std::mutex& mutex, Lookup lookup, bool onlyPendingOrVisible = false) noexcept {
    if (!requested) return false;
    try {
        std::scoped_lock lock(mutex);
        auto* record = lookup();
        if (!record || !record->p120ShortReadOnlyTerrain.enabled()) return false;
        auto& preview = record->p120ShortReadOnlyTerrain;
        if (onlyPendingOrVisible && !preview.hasPendingOrPossibleAir()) return false;
        preview.withhold();
        return true;
    } catch (...) {
        return false;
    }
}

template<class Record, class Lookup, class Authenticated, class Catalogue, class Directories,
         class ExactProject, class Send, class Reject>
[[nodiscard]] bool ForwardP120ShortLeafPreview(
    std::mutex& mutex, Lookup lookup, Authenticated authenticated, Catalogue catalogue, Directories directories,
    bool Record::*levelChunkSubmitted, bool Record::*requestColumnSubmitted, bool Record::*subChunkRequestForwarded,
    int protocol, std::uint32_t packetId, std::string_view body, packet_adapters::P120ShortPreviewPalette mode,
    ExactProject exactProject, Send send, Reject reject, packet_adapters::P120ReadOnlyVisualOptions options) {
    using namespace packet_adapters;
    using Status = P2225ChunkConversionStatus;
    bool reserved = false;
    bool needsFullSnapshot = false;
    bool witnessRequested = false;
    std::uint64_t runtime = 0;
    std::optional<std::int64_t> unique;
    const void* binding = nullptr;
    const bool column = packetId == 58U;
    const bool subChunk = packetId == 174U;
    const auto worldReady = [&](const Record& r) {
        return (packetId == 70U || directories(r)) &&
            (!subChunk || (r.*requestColumnSubmitted && r.*subChunkRequestForwarded)) &&
            (packetId != 21U || r.*levelChunkSubmitted);
    };
    {
        std::scoped_lock lock(mutex);
        auto* record = lookup();
        if (!record || !record->p120ShortReadOnlyTerrain.enabled()) return false;
        auto& preview = record->p120ShortReadOnlyTerrain;
        if (record->protocol != protocol || !authenticated(*record) || !worldReady(*record)) {
            if (!preview.hasPendingOrPossibleAir()) return true; // Preserve the ordinary pre-prefix drop.
        } else {
            binding = catalogue(*record); // Exact binding for this published StartGame.
            if (binding && record->startGamePlayerUniqueId) {
                runtime = record->startGameRuntimeId;
                unique = record->startGamePlayerUniqueId;
                needsFullSnapshot = preview.needsFullSnapshot();
                reserved = preview.beginTerrain(packetId, true, options.withholdUnprovenSubChunkRefresh());
                witnessRequested = subChunk && record->p120Pre662Spawn.needsRequestedTerrain();
            }
        }
    }
    const auto failed = [&] {
        (void)WithholdP120ShortLeafPreview(true, mutex, lookup);
        reject();
        return true;
    };
    if (!reserved) return failed();
    const auto currentLocked = [&]() -> Record* {
        auto* record = lookup(); // Retained exact native peer, protocol and generation.
        return record && record->protocol == protocol && authenticated(*record) && worldReady(*record) &&
            record->startGameRuntimeId == runtime && record->startGamePlayerUniqueId == unique &&
            catalogue(*record) == binding ? record : nullptr;
    };
    std::string target;
    P120UndimensionedChunkForm form = P120UndimensionedChunkForm::Inline;
    const bool compoundReply = subChunk && witnessRequested && options.compoundEnabled();
    P120ReadOnlyVisualProjection result;
    if (!needsFullSnapshot && !compoundReply)
        result.status = exactProject(target, form); // Same exact native projection as the ordinary route.
    if (compoundReply || needsFullSnapshot || ((column || subChunk) && result.status == Status::Unsupported)) {
        // New projections are confined to the first genuine requested
        // #174, not a second reply this old client may silently ignore.
        if (subChunk && options.extended() && !witnessRequested) return failed();
        auto selectedOptions = options;
        selectedOptions.reviewedDryZombieSpawnerTail &= subChunk && witnessRequested;
        selectedOptions.reviewedWetPlants &= subChunk && witnessRequested;
        selectedOptions.retainPrimaryType2WithExplicitRender &= subChunk && witnessRequested;
        selectedOptions.reviewedEarlyWetPlantVisual &= subChunk && witnessRequested;
        selectedOptions.reviewedCrossSectionWetPlants &= subChunk && witnessRequested;
        selectedOptions.retainWetPrimaryType2WithExplicitRender &= subChunk && witnessRequested;
        selectedOptions.reviewedWetSouthAnvil &= subChunk && witnessRequested;
        selectedOptions.reviewedDryBushAir &= subChunk && witnessRequested;
        selectedOptions.reviewedWetSmallFernVisual &= subChunk && witnessRequested;
        selectedOptions.reviewedWetLichenMask1 &= subChunk && witnessRequested;
        selectedOptions.reviewedMixedDryLeafAir &= subChunk && witnessRequested;
        selectedOptions.reviewedEarlyMixedFernVisual &= subChunk && witnessRequested;
        selectedOptions.reviewedP662MixedSmallFernAir &= subChunk && witnessRequested;
        selectedOptions.reviewedWetLichenFernBush &= subChunk && witnessRequested;
        selectedOptions.reviewedUnusedDryFire &= subChunk && witnessRequested;
        result = ProjectP2225P120ReviewedOlderVisualSnapshot(protocol, packetId, body, target, mode, selectedOptions, &form);
    }
    if (result.status != Status::Converted) return failed();

    const bool witness = witnessRequested && P120ProjectedSubChunkProvidesTerrain(target);
    {
        std::scoped_lock lock(mutex);
        auto* record = currentLocked();
        if (!record || !record->p120ShortReadOnlyTerrain.beforeSubmit(
                result.replacedVisualSlot || result.usedProtectedExactTerrain)) return true;
    }
    // A successful owner-matched call is not a receipt. The sticky
    // quarantine precedes it and is not released by a later strict frame.
    if (!send(std::move(target))) return failed();
    std::scoped_lock lock(mutex);
    auto* record = currentLocked();
    if (!record || !record->p120ShortReadOnlyTerrain.completeSubmission()) return true;
    auto& stage = record->p120Pre662Spawn;
    if (column) {
        record->*levelChunkSubmitted = true;
        const bool requested = form == P120UndimensionedChunkForm::SubChunksRequested;
        if (requested) record->*requestColumnSubmitted = true;
        stage.columnSubmitted(requested);
    } else if (packetId == 121U) {
        stage.publisherSubmitted();
    } else if (witness) {
        stage.requestedTerrainSubmitted();
    }
    return true;
}

} // namespace magicstar::native
