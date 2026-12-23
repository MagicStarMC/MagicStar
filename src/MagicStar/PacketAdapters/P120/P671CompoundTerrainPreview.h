#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <optional>
#include <vector>

#include "MagicStar/PacketAdapters/P120/P120ReadOnlyLeafTerrain.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedWetPlantDelivery.h"
#include "MagicStar/PacketAdapters/P120/P120ReviewedUnusedFireSlots.h"
#include "MagicStar/PacketAdapters/P120/P671PrimaryHeightPreview.h"

namespace magicstar::packet_adapters::detail {

// Same complete typed state, hash and permitted water overlay in BDS 26.60.6
// (Helix 8dbf6f6) and 1.20.80.05 (BDS f86a4c3, Cloudburst 838db15).
inline constexpr std::uint32_t kP671ExactAirState = 0xdbf44120U;
inline constexpr std::uint32_t kP671ExactWaterSource = 0x483b8b2aU; // liquid_depth: Int = 0
inline constexpr std::uint32_t kP671DownBubbleColumn = 0xcc76d0e3U;  // drag_down: Byte = 1
inline constexpr std::uint32_t kP671GlowLichenFace4 = 0x2e7ee6d9U;
inline constexpr std::uint32_t kP671GlowLichenFace32 = 0x9517c79dU;

[[nodiscard]] inline bool P671HasReviewedExactWaterOverlay(const NetworkSubChunkView& storage) {
    return storage.allTwoLayerBlocksMatch(
        [](std::size_t layer, std::uint32_t id) {
            return layer == 0 || id == kP671ExactAirState || id == kP671ExactWaterSource;
        },
        [](std::uint32_t primary, std::uint32_t overlay) {
            if (overlay == kP671ExactAirState) return true;
            return overlay == kP671ExactWaterSource &&
                (primary == kP671DownBubbleColumn || primary == kP671GlowLichenFace4 ||
                 primary == kP671GlowLichenFace32);
        });
}

[[nodiscard]] inline bool P671HasDifferentExplicitHeightMaps(const P2225SubChunkEntryView& entry) {
    return P671HasCanonicalHeightRows(entry.maps[0]) && P671HasCanonicalHeightRows(entry.maps[1]) &&
           entry.maps[0].rows != entry.maps[1].rows;
}

enum class P671CompoundTailPolicy { NoTail, OneReviewedDrySpawner };

struct P671CompoundTerrainProjection {
    P2225ChunkConversionStatus status = P2225ChunkConversionStatus::Unsupported;
    bool usedProtectedCompatibility = false; // Independent of any substituted block.
    bool usedDryBushVisual = false;
    bool usedWetSmallFernVisual = false;
    bool usedMixedDryLeafVisual = false;
};

// A genuine native #174 body takes one atomic path. The dry mapper is never
// called for two storages, even if another entry in this same batch is dry.
// The existing single-map writer gets the original entry, not the proof copy.
template<class DryProject>
[[nodiscard]] inline P671CompoundTerrainProjection ConvertP671CompoundRequestedTerrain(
    std::string_view body, std::string& output, P671OrdinaryGroundNetworkIds mode,
    bool keepCopyMarkerPrimary, bool retainPrimaryWhenBothExplicit, bool exactTwoLayerWater,
    const DryProject& projectDry, P671CompoundTailPolicy tailPolicy = P671CompoundTailPolicy::NoTail,
    P120ExactWetPlantOptions wetPlantOptions = {}) {
    using Status = P2225ChunkConversionStatus;
    const bool spawnerPreview = tailPolicy == P671CompoundTailPolicy::OneReviewedDrySpawner;
    const bool wetPlantPreview = wetPlantOptions.enabled();
    const bool wetCombination = wetPlantOptions.wetCombination();
    const bool mixedLeafLichen = wetPlantOptions.mixedLeafLichen();
    const bool lichenFernBush = wetPlantOptions.lichenFernBush();
    const bool unusedDryFire = wetPlantOptions.unusedDryFire();
    const bool visualFern = wetPlantOptions.smallFern == P120WetSmallFernPolicy::Canonical;
    const bool hideBush = wetCombination && wetPlantOptions.hideDryBush;
    const auto bushAir = hideBush ? GetP120ReviewedAirNetworkId(671U, true) : std::nullopt;
    if ((wetPlantOptions.smallFern != P120WetSmallFernPolicy::Disabled && !visualFern) ||
        (wetPlantOptions.wantsMixedLeafLichen() && !mixedLeafLichen) ||
        (hideBush && !bushAir) ||
        (wetPlantOptions.reviewLichenFernBush && !lichenFernBush) ||
        (wetPlantOptions.reviewUnusedDryFire && (!unusedDryFire || !retainPrimaryWhenBothExplicit)) ||
        (visualFern && ((!lichenFernBush && (wetCombination || wetPlantOptions.keepPrimaryType2)) ||
                        !retainPrimaryWhenBothExplicit ||
                        !wetPlantOptions.allowWetPlants || !exactTwoLayerWater)) ||
        (wetPlantPreview && spawnerPreview) || (wetPlantOptions.allowWetPlants && !exactTwoLayerWater) ||
        (wetCombination && (!wetPlantOptions.allowWetPlants || !wetPlantOptions.keepPrimaryType2 || !exactTwoLayerWater)) ||
        mode != P671OrdinaryGroundNetworkIds::StateHashes ||
        (!retainPrimaryWhenBothExplicit && !exactTwoLayerWater && !spawnerPreview) ||
        (spawnerPreview && exactTwoLayerWater)) return {};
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
    const auto world = kP671ChunkBounds[0];
    auto protectedCompatibility = false;
    bool usedSpawner = false;
    bool usedWetPlantPolicy = false;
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
    P671SubChunkTarget::WriteHeader(header, candidate);
    for (std::uint32_t i = 0; i < header.count; ++i) {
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
            const auto absolute = static_cast<std::int64_t>(center[axis]) + std::bit_cast<std::int8_t>(byte);
            if (axis == 1) {
                if (absolute != storage->absoluteY() || absolute < world.minimumSection ||
                    absolute >= static_cast<std::int64_t>(world.minimumSection) + world.sectionCount)
                    return {Status::Malformed};
            } else if (!P120DrySnapshotSectionFitsBlockAxis(absolute)) return {};
            positions[i] |= std::uint32_t{byte} << (axis * 8);
        }

        const bool twoLayers = storage->layerCount() == 2;
        std::optional<P120WetPlantOverlayProof> wetPlants;
        if (twoLayers) {
            if (!exactTwoLayerWater) return {};
            if (wetPlantPreview) {
                wetPlants = VerifyP120WetPlantOverlay(
                    *storage, 671U, true, wetPlantOptions.allowWetPlants, false,
                    wetCombination && wetPlantOptions.allowWetAnvil,
                    wetCombination ? &verticalBoundaries[i] : nullptr, wetPlantOptions.smallFern, mixedLeafLichen,
                    lichenFernBush, unusedDryFire);
                if (!wetPlants) return {};
            } else if (!P671HasReviewedExactWaterOverlay(*storage)) return {};
        }
        if (unusedDryFire) {
            if (wetPlants && (usedFireWetFace2 += wetPlants->lichenFernUse().face2) > 3U) return {};
            usedFireExplicitHeight |= P120IsReviewedFernPrimary(*entry);
        }
        const bool fernHere = wetPlants && wetPlants->usedWetSmallFernVisual();
        if (fernHere && (!P120IsReviewedFernPrimary(*entry) || !wetPlants->usedReviewedPlants())) return {};
        usedWetFern |= fernHere;
        const bool extendedWaterHere = wetPlants && wetPlants->usedScopedWetMapping();
        const bool keepWetType2 = wetCombination && wetPlants && twoLayers && P120IsReviewedType2Primary(*entry);
        const bool keepType2 = !carrier && ((wetPlantOptions.keepPrimaryType2 && !twoLayers &&
            P120IsReviewedType2Primary(*entry)) || keepWetType2);
        if (mixedLeafLichen && wetPlants && !mixedUse.add(wetPlants->mixedLeafLichenUse())) return {};
        if (lichenFernBush && wetPlants && !lichenFernUse.add(wetPlants->lichenFernUse())) return {};
        if (mixedLeafLichen || lichenFernBush) usedDryType2 |= keepType2 && !twoLayers;
        usedWetPlantPolicy |= extendedWaterHere || keepType2;
        usedWetType2 |= keepWetType2;
        usedWetAnvil |= wetPlants && wetPlants->usedReviewedAnvil();
        // Don't broaden the old copy-marker handling: only the preexisting
        // flag permits it and its accepted source shape stays exactly the same.
        const bool keepMarker = !carrier && keepCopyMarkerPrimary && P671IsReviewedPrimaryAndRenderCopyMarker(*entry);
        const bool keepExplicit = !carrier && retainPrimaryWhenBothExplicit && P671HasDifferentExplicitHeightMaps(*entry);
        auto proof = *entry;
        if (keepMarker || keepExplicit || keepType2) proof.maps[1] = {};
        if (carrier) proof.payload = entry->payload->substr(0, storage->consumedBytes());
        if (P671GroundSubChunkTarget::RejectionReasons(proof, &*storage) != 0) return {};

        std::optional<std::string> reviewedTail;
        if (carrier) {
            // The carrier uses its unchanged strict maps and palette. In
            // particular neither the copy marker nor a second differing map
            // may be relaxed here. Reuse the existing bounded one-root NBT
            // handling against the actual native position and exact block.
            if ((entry->maps[0].rows && !P671HasCanonicalHeightRows(entry->maps[0])) ||
                (entry->maps[1].rows && !P671HasCanonicalHeightRows(entry->maps[1]))) return {};
            reviewedTail = P671GroundSubChunkTarget::ProjectReviewedTail(header, *entry, *storage, sourceTail);
            if (!reviewedTail || reviewedTail->empty() || reviewedTail->size() >= sourceTail.size() ||
                !P671HasUniqueStrictSpawnerVoxel(*storage)) return {};
            usedSpawner = true;
        }
        protectedCompatibility |= carrier || twoLayers || keepExplicit || keepMarker || keepType2;

        P120UnusedFireSlotEvidence fireSlots;
        const bool watchFire = unusedDryFire && !carrier && !twoLayers;
        bool allSlotsMapped = true;
        bool usedBushSlot = false;
        const auto project = [&](std::uint32_t id) -> std::optional<std::uint32_t> {
            if (unusedDryFire && !watchFire && P120ReviewedUnusedFireBit(id)) {
                // A wet fire slot is not this dry unused repair, even if its
                // index is never selected; preserve only independently exact water.
                allSlotsMapped = false;
                return std::nullopt;
            }
            auto target = carrier || extendedWaterHere ? ProjectP2225TerrainToP671(id)
                : twoLayers ? ProjectP671ReviewedExactTerrain(id, mode) : projectDry(id);
            if (extendedWaterHere) {
                if (const auto pinned = wetPlants->project(id)) {
                    target = !target || target == pinned ? pinned : std::nullopt;
                } else if (!target && wetPlants->permitsExistingP671SoilUnderAir(*storage, id)) {
                    target = ProjectP2225TerrainToP671WithOrdinaryGround(id, mode);
                }
            }
            if (!target && hideBush && !carrier && !twoLayers && id == kP2225ReviewedDryBushHash) {
                target = bushAir;
                usedBushSlot = true;
            }
            if (watchFire) fireSlots.observe(id, target);
            allSlotsMapped &= target.has_value();
            return target;
        };
        std::string projectedStorage;
        NetworkSubChunkRewriteDiagnostics details;
        if (!storage->rewritePalettes(project, projectedStorage, &details))
            return {details.failure == NetworkSubChunkRewriteFailure::OutputBudget ? Status::TooLarge : Status::Unsupported};
        if (watchFire && fireSlots.mentionsFire()) {
            if (usedFireCarrier || !fireSlots.verifies(*storage, details, 671U, true,
                    [&](auto source) { return ProjectP671ReviewedExactTerrain(source, mode); })) return {};
            usedFireCarrier = true;
        } else if (!allSlotsMapped) return {};
        if (usedBushSlot) {
            const auto references = P120ReferencedDryBushCount(*storage);
            if (!references || ((lichenFernBush || unusedDryFire) &&
                    (usedDryBush || references > (unusedDryFire ? 3U : 2U)))) return {};
            usedDryBush = true;
        }
        if (reviewedTail) {
            if (!projectedStorage.ends_with(sourceTail)) return {Status::Malformed};
            projectedStorage.resize(projectedStorage.size() - sourceTail.size());
            projectedStorage.append(*reviewedTail); // The one verified root can only shrink.
        }
        // rewritePalettes keeps the same storage headers, positions, slot
        // count/order, packed indices and padding. No unused slot gets an alias.
        if (!P671SubChunkTarget::WriteEntry(*entry, projectedStorage, candidate)) return {Status::TooLarge};
    }
    if (!cursor.Finished()) return {Status::Malformed};
    if ((spawnerPreview && !usedSpawner) || (wetPlantPreview && !usedWetPlantPolicy) ||
        (visualFern && !usedWetFern)) return {};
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
    return {Status::Converted, protectedCompatibility || usedDryBush || usedWetFern,
            usedDryBush, usedWetFern, mixedLeafLichen};
}

} // namespace magicstar::packet_adapters::detail
