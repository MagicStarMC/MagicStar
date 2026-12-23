#pragma once

#include "MagicStar/PacketAdapters/P120/P120OrdinaryGroundDelivery.h"
#include "MagicStar/PacketAdapters/P120/P120ReadOnlyLeafTerrain.h"

namespace magicstar::packet_adapters {

enum class P120ShortPreviewPalette : std::uint8_t { PaletteOrdinals, StateHashes };

namespace detail {

// Independently decoded by the pinned 589/594/618/622/630 codecs: old
// #58 is X/Z-only; old uncached #174 is dimensioned with one heightmap
// and a fixed entry count. Share only their proven envelopes, not block
// IDs, packet authorization or the StartGame disclosure mode.
template<std::uint32_t Protocol, bool TargetHashes, class Project>
[[nodiscard]] inline P120ReadOnlyLeafProjection ProjectP2225ShortReadOnlyLeafSnapshot(
    std::uint32_t packetId, std::string_view body, std::string& output,
    P120UndimensionedChunkForm& form, Project exact) {
    return ProjectP2225P120ReadOnlyDimensionedLeafSnapshot<Protocol, TargetHashes, P120UncachedOverworldSubChunkTarget>(
        packetId, body, output, exact,
        [&](std::string_view b, std::string& out, const auto& project) {
            return ConvertP120UndimensionedOverworldChunk(b, out, project, &form);
        },
        [](std::string_view b, std::string& out, const auto& project) {
            return ConvertP120UncachedOverworldSubChunk(b, out, project);
        });
}

} // namespace detail

[[nodiscard]] inline P120ReadOnlyLeafProjection ProjectP2225P120UndimensionedReadOnlyLeafSnapshot(
    int protocol, std::uint32_t packetId, std::string_view body, std::string& output,
    P120ShortPreviewPalette publishedMode, P120UndimensionedChunkForm& form) {
    const bool hashes = publishedMode == P120ShortPreviewPalette::StateHashes;
    const bool ordinals = publishedMode == P120ShortPreviewPalette::PaletteOrdinals;
    switch (protocol) {
    case 589:
        if (!ordinals) break;
        return detail::ProjectP2225ShortReadOnlyLeafSnapshot<589, false>(packetId, body, output, form,
            [](std::uint32_t id) { return ProjectP2225TerrainToP589WithOrdinaryGround(id, P589TerrainNetworkIds::PaletteOrdinals); });
    case 594:
        if (!ordinals) break;
        return detail::ProjectP2225ShortReadOnlyLeafSnapshot<594, false>(packetId, body, output, form,
            [](std::uint32_t id) { return ProjectP2225TerrainToP594WithOrdinaryGround(id, P594TerrainNetworkIds::PaletteOrdinals); });
    case 618:
        if (!hashes) break;
        return detail::ProjectP2225ShortReadOnlyLeafSnapshot<618, true>(packetId, body, output, form,
            [](std::uint32_t id) { return ProjectP2225TerrainToP618WithOrdinaryGround(id, P618TerrainNetworkIds::StateHashes); });
    case 622:
        if (!hashes) break;
        return detail::ProjectP2225ShortReadOnlyLeafSnapshot<622, true>(packetId, body, output, form,
            [](std::uint32_t id) { return ProjectP2225TerrainToP622WithOrdinaryGround(id, P622TerrainNetworkIds::StateHashes); });
    case 630:
        if (!hashes) break;
        return detail::ProjectP2225ShortReadOnlyLeafSnapshot<630, true>(packetId, body, output, form,
            [](std::uint32_t id) { return ProjectP2225TerrainToP630WithOrdinaryGround(id, P630TerrainNetworkIds::StateHashes); });
    default: break;
    }
    return {};
}

} // namespace magicstar::packet_adapters
