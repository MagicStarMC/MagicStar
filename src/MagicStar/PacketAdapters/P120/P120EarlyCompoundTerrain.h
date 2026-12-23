#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <optional>
#include <vector>

#include "MagicStar/PacketAdapters/P120/P120OrdinaryGroundDelivery.h"
#include "MagicStar/PacketAdapters/P120/P120ReadOnlyLeafTerrain.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedWaterOverlay.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedOverlayDryGround.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedOverlayDrySandGrass.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedWetPlantDelivery.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedUnusedFireSlots.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedZombieSpawnerTargets.h"
#include "MagicStar/PacketAdapters/P120/P671GroundDelivery.h"
#include "MagicStar/PacketAdapters/P120/P662ReviewedWaterOverlay.h"
#include "MagicStar/PacketAdapters/P120/P662ReviewedOverlayDryDirt.h"

namespace magicstar::packet_adapters::detail {

[[nodiscard]] constexpr bool HasP120ScopedCompoundTerrain(std::uint32_t protocol, bool hashes) {
    return protocol == 662U ? HasP662ReviewedWaterOverlay(hashes)
                            : HasP120ReviewedWaterOverlay(protocol, hashes);
}

// This is the unchanged-state path, not the ordinary-ground alias layer.
// The 589/594 ordinal maps traverse the 622 migrations through the 618
// catalogue. First prove the same typed hash there so those cannot leak.
template<std::uint32_t Protocol, bool Hashes>
[[nodiscard]] inline std::optional<std::uint32_t> ProjectP120EarlyExactWetState(std::uint32_t source) {
    static_assert(HasP120ScopedCompoundTerrain(Protocol, Hashes));
    if constexpr (!Hashes) {
        if constexpr (Protocol == 649) {
            return ProjectP2225TerrainToP649(source, P649TerrainNetworkIds::PaletteOrdinals);
        } else {
            const auto hash = ProjectP2225TerrainToP618(source, P618TerrainNetworkIds::StateHashes);
            if (!hash || *hash != source) return std::nullopt;
            if constexpr (Protocol == 589)
                return ProjectP2225TerrainToP589(source, P589TerrainNetworkIds::PaletteOrdinals);
            else
                return ProjectP2225TerrainToP594(source, P594TerrainNetworkIds::PaletteOrdinals);
        }
    } else {
        const auto exact = [source] {
            if constexpr (Protocol == 618) return ProjectP2225TerrainToP618(source, P618TerrainNetworkIds::StateHashes);
            else if constexpr (Protocol == 622) return ProjectP2225TerrainToP622(source, P622TerrainNetworkIds::StateHashes);
            else if constexpr (Protocol == 630) return ProjectP2225TerrainToP630(source, P630TerrainNetworkIds::StateHashes);
            else return ProjectP2225TerrainToP662(source);
        }();
        return exact && *exact == source ? exact : std::nullopt;
    }
}

template<std::uint32_t Protocol, bool Hashes>
[[nodiscard]] inline bool P120EarlyWetModeMatchesPinnedTargets() {
    const auto* target = [] {
        if constexpr (Protocol == 662) return GetP662ReviewedWaterOverlayTarget(Hashes);
        else return GetP120ReviewedWaterOverlayTarget(Protocol, Hashes);
    }();
    if (!target) return false;
    // Independently proved identical source typed states; compare them
    // against the family-specific old output, including real ordinals.
    const auto exact = ProjectP120EarlyExactWetState<Protocol, Hashes>;
    return exact(kP2225ReviewedP120OverlayAir) == target->air &&
           exact(kP2225ReviewedP120OverlaySourceWater) == target->sourceWater &&
           exact(kP2225ReviewedP120OverlayDownBubble) == target->downBubbleColumn &&
           exact(kP2225ReviewedP120OverlayLichenFace4) == target->glowLichenFace4 &&
           exact(kP2225ReviewedP120OverlayLichenFace32) == target->glowLichenFace32;
}

enum class P120OlderCompoundTailPolicy { NoTail, OneReviewedDryZombieSpawner };

struct P120EarlyCompoundTerrainResult {
    P2225ChunkConversionStatus status = P2225ChunkConversionStatus::Unsupported;
    bool usedProtectedCompoundTerrain = false; // Not the submission or delivery of a reply.
    bool usedEarlyVisualWetPlants = false; // These two clients have different visual/selection boxes.
    bool usedDryBushVisual = false;
    bool usedWetSmallFernVisual = false;
    bool usedMixedDryLeafVisual = false;
};

// The caller has independently selected this family's old #174 wire and
// validated its modern height policy. Each dry section can use its prior
// scoped mappings; a wet section never calls that dry projector.
template<std::uint32_t Protocol, bool Hashes, class DryProject, class ValidateEntry>
[[nodiscard]] inline P120EarlyCompoundTerrainResult ConvertP120EarlyCompoundTerrain(
    std::string_view body, std::string& output, bool allowExactWater, bool allowReviewedAirGround,
    bool allowP662DryDirt, P120ReviewedOverlayDrySandGrassOptions reviewedSandGrass,
    const DryProject& projectDry, const ValidateEntry& validateEntry,
    P120OlderCompoundTailPolicy tailPolicy = P120OlderCompoundTailPolicy::NoTail,
    P120ExactWetPlantOptions wetPlantOptions = {}, P120FireCarrierOrdinaryProject ordinaryForFire = nullptr) {
    using Status = P2225ChunkConversionStatus;
    using Target = P120UncachedOverworldSubChunkTarget;
    static_assert(HasP120ScopedCompoundTerrain(Protocol, Hashes));
    const bool spawnerPreview = tailPolicy == P120OlderCompoundTailPolicy::OneReviewedDryZombieSpawner;
    const bool wetPlantPreview = wetPlantOptions.enabled();
    const bool earlyWetVisual = wetPlantOptions.visualOnlyEarly;
    const bool wetCombination = wetPlantOptions.wetCombination();
    const bool mixedLeafLichen = wetPlantOptions.mixedLeafLichen();
    const bool lichenFernBush = wetPlantOptions.lichenFernBush();
    const bool unusedDryFire = wetPlantOptions.unusedDryFire();
    const bool visualFern = wetPlantOptions.smallFern != P120WetSmallFernPolicy::Disabled;
    const bool earlyFernParity = wetPlantOptions.smallFern == P120WetSmallFernPolicy::EarlyOrdinalVisual;
    const bool fernParity = earlyFernParity || wetPlantOptions.smallFern == P120WetSmallFernPolicy::P662AirVisual;
    const bool auditedEarlyPlants = earlyWetVisual || earlyFernParity;
    const bool hideBush = wetCombination && wetPlantOptions.hideDryBush;
    const auto bushAir = hideBush ? GetP120ReviewedAirNetworkId(Protocol, Hashes) : std::nullopt;
    if ((wetPlantOptions.wantsMixedLeafLichen() && !mixedLeafLichen) ||
        (hideBush && !bushAir) ||
        (wetPlantOptions.reviewLichenFernBush && !lichenFernBush) ||
        (wetPlantOptions.reviewUnusedDryFire && (!unusedDryFire || !ordinaryForFire)) ||
        (visualFern && ((!lichenFernBush && (wetCombination || wetPlantOptions.keepPrimaryType2 || earlyWetVisual)) ||
                        !wetPlantOptions.allowWetPlants || !allowExactWater ||
                        !P120ScopedWetSmallFernTarget(wetPlantOptions.smallFern, Protocol, Hashes))) ||
        (earlyFernParity && !P120EarlyReadOnlyWetPlantVisualTarget(Protocol, Hashes)) ||
        (spawnerPreview && (allowExactWater || !HasP120ReviewedZombieSpawner(Protocol, Hashes) || wetPlantPreview)) ||
        (wetPlantPreview && !auditedEarlyPlants && !HasP120ReviewedWetPlantTarget(Protocol, Hashes)) ||
        (wetPlantOptions.allowWetPlants && !allowExactWater) ||
        (wetCombination && (!wetPlantOptions.allowWetPlants || !wetPlantOptions.keepPrimaryType2 ||
                            !allowExactWater ||
                            (wetPlantOptions.allowWetAnvil && !HasP120ReviewedWetAnvilTarget(Protocol, Hashes)))) ||
        (earlyWetVisual && (!wetPlantOptions.allowWetPlants || !wetPlantOptions.keepPrimaryType2 ||
                            !P120EarlyReadOnlyWetPlantVisualTarget(Protocol, Hashes)))) return {};
    if (body.size() > kP2225ChunkBodyBudget) return {Status::TooLarge};
    ChunkCursor cursor(body);
    const auto header = ReadP2225SubChunkHeader(cursor);
    if (!cursor.Valid()) return {Status::Malformed};
    constexpr std::uint32_t maxEntries = 1024;
    if (header.cached || header.dimension != 0 || header.count == 0 || header.count > maxEntries) return {};
    if (header.count > cursor.Remaining() / 10) return {Status::Malformed};

    std::array<std::int32_t, 3> center{};
    for (std::size_t axis = 0; axis < center.size(); ++axis)
        center[axis] = std::bit_cast<std::int32_t>(wire::little32(header.center.substr(axis * 4, 4)));
    std::array<std::uint32_t, maxEntries> positions{};
    const auto world = kP120SubChunkOverworld;
    bool usedWet = false;
    bool usedSpawner = false;
    bool usedWetPlants = false;
    bool usedType2Primary = false;
    bool usedWetType2 = false;
    bool usedWetAnvil = false;
    bool usedDryBush = false;
    bool usedWetFern = false;
    bool usedDryType2 = false;
    P120MixedLeafLichenUse mixedUse;
    P120WetLichenFernUse lichenFernUse;
    bool usedFireCarrier = false, usedFireExplicitHeight = false;
    unsigned usedFireWetFace2 = 0;
    std::vector<P120WetVerticalBoundary> verticalBoundaries;
    if (wetCombination) verticalBoundaries.resize(header.count); // Max 1024 * 64 bytes.
    std::string candidate;
    Target::WriteHeader(header, candidate);
    for (std::uint32_t n = 0; n < header.count; ++n) {
        const auto entry = ReadP2225SubChunkEntry(cursor);
        if (!entry) return {Status::Malformed};
        if (entry->result != 1 || !entry->payload || entry->blob) return {};
        const auto storage = NetworkSubChunkView::readPrefix(*entry->payload);
        if (!storage) return {Status::Malformed};
        const auto sourceTail = entry->payload->substr(storage->consumedBytes());
        const bool carrier = !sourceTail.empty();
        if ((carrier && (!spawnerPreview || usedSpawner)) ||
            (storage->layerCount() != 1 && (spawnerPreview || storage->layerCount() != 2))) return {};

        for (std::size_t axis = 0; axis < center.size(); ++axis) {
            const auto byte = static_cast<std::uint8_t>(entry->offsets[axis]);
            const auto section = static_cast<std::int64_t>(center[axis]) + std::bit_cast<std::int8_t>(byte);
            if (axis == 1) {
                if (section != storage->absoluteY() || section < world.minimumSection ||
                    section >= static_cast<std::int64_t>(world.minimumSection) + world.sectionCount)
                    return {Status::Malformed};
            } else if (!P120DrySnapshotSectionFitsBlockAxis(section)) return {};
            positions[n] |= std::uint32_t{byte} << (axis * 8);
        }
        const bool wet = storage->layerCount() == 2;
        std::optional<P120WetPlantOverlayProof> wetPlants;
        if (wet && wetPlantPreview) {
            wetPlants = VerifyP120WetPlantOverlay(*storage, Protocol, Hashes, wetPlantOptions.allowWetPlants,
                auditedEarlyPlants, wetCombination && wetPlantOptions.allowWetAnvil,
                wetCombination ? &verticalBoundaries[n] : nullptr, wetPlantOptions.smallFern, mixedLeafLichen,
                lichenFernBush, unusedDryFire);
            if (!wetPlants) return {};
        }
        if (unusedDryFire) {
            if (wetPlants && (usedFireWetFace2 += wetPlants->lichenFernUse().face2) > 3U) return {};
            usedFireExplicitHeight |= P120IsReviewedFernPrimary(*entry);
        }
        const bool fernHere = wetPlants && wetPlants->usedWetSmallFernVisual();
        if (fernHere && (!P120IsReviewedFernPrimary(*entry) || !wetPlants->usedReviewedPlants() ||
                         (fernParity && (usedWetFern || !wetPlants->usedBothTallSeagrassHalves())))) return {};
        usedWetFern |= fernHere;
        const bool keepWetType2 = wetCombination && wetPlants && wet && P120IsReviewedType2Primary(*entry);
        const bool keepType2 = !carrier && ((wetPlantOptions.keepPrimaryType2 && !wet &&
            P120IsReviewedType2Primary(*entry)) || keepWetType2);
        if (mixedLeafLichen && wetPlants && !mixedUse.add(wetPlants->mixedLeafLichenUse())) return {};
        if (lichenFernBush && wetPlants && !lichenFernUse.add(wetPlants->lichenFernUse())) return {};
        if (mixedLeafLichen || lichenFernBush) usedDryType2 |= keepType2 && !wet;
        auto proof = *entry;
        if (keepType2) proof.maps[1] = {};
        if (carrier) proof.payload = entry->payload->substr(0, storage->consumedBytes());
        if (!validateEntry(proof, *storage, carrier)) return {};

        std::optional<std::string> reviewedTail;
        if (carrier) {
            P120ReviewedSpawnerObservation original;
            // Reuse the already verified bounded source NBT/position proof.
            // Its old root shape is independently pinned for each target
            // below; the 671 numeric registry is never used as that target.
            reviewedTail = P671GroundSubChunkTarget::ProjectReviewedTail(header, *entry, *storage, sourceTail, &original);
            if (!reviewedTail || reviewedTail->empty() || reviewedTail->size() >= sourceTail.size()) return {};
            const auto target = ProjectP2225ReviewedP120ZombieSpawnerBlock(
                original.nativeBlockHash, original.nativeActor, Protocol, Hashes);
            if (!target || ProjectP120EarlyExactWetState<Protocol, Hashes>(original.nativeBlockHash) != target ||
                !P671HasUniqueStrictSpawnerVoxel(*storage)) return {};
            usedSpawner = true;
        }
        const bool extendedWaterHere = wetPlants && wetPlants->usedScopedWetMapping();
        usedWetPlants |= wetPlants && wetPlants->usedReviewedPlants();
        usedType2Primary |= keepType2;
        usedWetType2 |= keepWetType2;
        usedWetAnvil |= wetPlants && wetPlants->usedReviewedAnvil();
        std::optional<P120ReviewedOverlayDryGroundProof> airGround;
        std::optional<P662ReviewedOverlayDryDirtProof> p662DryDirt;
        std::optional<P120ReviewedOverlayDrySandGrassProof> sandGrass;
        if (wet) {
            if (!allowExactWater || (!usedWet && !P120EarlyWetModeMatchesPinnedTargets<Protocol, Hashes>()))
                return {};
            const P120ReviewedOverlayDryGroundContext overlayContext{
                .dimension = header.dimension, .verifiedNativeSource = true, .verifiedNoBlockEntities = true,
                .reviewedPlantWater = extendedWaterHere ? &*wetPlants : nullptr};
            if constexpr (HasP120ReviewedOverlayDrySand(Protocol, Hashes)) {
                if (reviewedSandGrass.sand || reviewedSandGrass.grass) {
                    sandGrass = VerifyP2225P120ReviewedOverlayDrySandGrass(
                        *storage, Protocol, Hashes, overlayContext, reviewedSandGrass);
                    if (!sandGrass) return {};
                }
            }
            if constexpr (Protocol == 662) {
                if (allowReviewedAirGround) return {}; // Six-family allowance is separate.
                if (allowP662DryDirt) {
                    p662DryDirt = VerifyP2225P662ReviewedOverlayDryDirt(*storage, Hashes, overlayContext);
                    if (!p662DryDirt) return {};
                } else if (!sandGrass && !extendedWaterHere && !P662HasReviewedWaterOverlay(*storage, Hashes)) return {};
            } else if (allowReviewedAirGround) {
                airGround = VerifyP2225P120ReviewedOverlayDryGround(*storage, Protocol, Hashes, overlayContext);
                if (!airGround) return {};
            } else if (!sandGrass && !extendedWaterHere && !P120HasReviewedWaterOverlay(*storage, Protocol, Hashes)) return {};
        }
        usedWet |= wet;

        P120UnusedFireSlotEvidence fireSlots;
        const bool watchFire = unusedDryFire && !carrier && !wet;
        bool everySlotMapped = true;
        bool usedBushSlot = false;
        const auto project = [&](std::uint32_t id) -> std::optional<std::uint32_t> {
            if (unusedDryFire && !watchFire && P120ReviewedUnusedFireBit(id)) {
                // A wet fire slot is not this dry unused repair, even if its
                // index is never selected; preserve only independently exact water.
                everySlotMapped = false;
                return std::nullopt;
            }
            std::optional<std::uint32_t> mapped;
            if (carrier) {
                // Check every slot, including unused ones. No dry display or
                // historical soil aliases can enter the real entity's layer.
                mapped = ProjectP120EarlyExactWetState<Protocol, Hashes>(id);
            } else if (wet) {
                mapped = ProjectP120EarlyExactWetState<Protocol, Hashes>(id);
                const auto pinned = extendedWaterHere ? wetPlants->project(id) : std::nullopt;
                if (pinned) {
                    mapped = !mapped || mapped == pinned ? pinned : std::nullopt;
                } else {
                    // All existing historical rows still require their own
                    // source-air proof, not just an accepted plant overlay.
                    if constexpr (Protocol == 662) {
                        if (!mapped && p662DryDirt) mapped = p662DryDirt->project(id);
                    } else if (!mapped && airGround) mapped = airGround->project(id);
                    if (!mapped && sandGrass) mapped = sandGrass->project(id);
                }
            } else {
                mapped = projectDry(id);
                if (!mapped && hideBush && id == kP2225ReviewedDryBushHash) {
                    mapped = bushAir;
                    usedBushSlot = true;
                }
            }
            if (watchFire) fireSlots.observe(id, mapped);
            everySlotMapped &= mapped.has_value();
            return mapped;
        };
        std::string projectedStorage;
        NetworkSubChunkRewriteDiagnostics details;
        if (!storage->rewritePalettes(project, projectedStorage, &details))
            return {details.failure == NetworkSubChunkRewriteFailure::OutputBudget ? Status::TooLarge : Status::Unsupported};
        if (watchFire && fireSlots.mentionsFire()) {
            if (usedFireCarrier || !fireSlots.verifies(*storage, details, Protocol, Hashes,
                    ordinaryForFire)) return {};
            usedFireCarrier = true;
        } else if (!everySlotMapped) return {};
        if (usedBushSlot) {
            const auto references = P120ReferencedDryBushCount(*storage);
            if (!references || ((lichenFernBush || unusedDryFire) &&
                    (usedDryBush || references > (unusedDryFire ? 3U : 2U)))) return {};
            usedDryBush = true;
        }
        if (reviewedTail) {
            if (!projectedStorage.ends_with(sourceTail)) return {Status::Malformed};
            projectedStorage.resize(projectedStorage.size() - sourceTail.size());
            projectedStorage.append(*reviewedTail); // Verified suffix can only shrink.
        }
        // Copy native storage layouts, indices and padding unchanged;
        // the old writer sees the original primary, not a validation view.
        if (!Target::WriteEntry(*entry, projectedStorage, candidate)) return {Status::TooLarge};
    }
    if (!cursor.Finished()) return {Status::Malformed};
    const bool usedWetPlantPolicy = usedWetPlants || usedType2Primary;
    if ((spawnerPreview && !usedSpawner) || (wetPlantPreview && !usedWetPlantPolicy) ||
        (earlyWetVisual && !(usedWetPlants && usedType2Primary)) || (visualFern && !usedWetFern)) return {};
    if (wetCombination) {
        const bool requiredUses = unusedDryFire ? (usedFireCarrier && usedFireExplicitHeight && usedDryBush &&
                                                  usedFireWetFace2 != 0)
            : lichenFernBush ? (usedDryType2 && usedDryBush && lichenFernUse.complete())
            : mixedLeafLichen ? (usedDryType2 && mixedUse.consumedBoth())
                              : hideBush ? usedDryBush : usedWetAnvil;
        if (!usedWetType2 || !requiredUses ||
            !P120MatchWholeWetVerticalBoundaries({positions.data(), header.count}, verticalBoundaries)) return {};
    } else {
        const auto usedEnd = positions.begin() + header.count;
        std::sort(positions.begin(), usedEnd);
        if (std::adjacent_find(positions.begin(), usedEnd) != usedEnd) return {};
    }
    output.swap(candidate);
    return {Status::Converted, usedWet || usedSpawner || usedWetPlantPolicy || usedDryBush || usedWetFern,
            auditedEarlyPlants && usedWetPlants, usedDryBush, usedWetFern, mixedLeafLichen};
}

} // namespace magicstar::packet_adapters::detail
