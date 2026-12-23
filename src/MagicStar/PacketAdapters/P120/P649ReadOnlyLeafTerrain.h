#pragma once

#include "MagicStar/PacketAdapters/P120/P120ReadOnlyLeafTerrain.h"
#include "MagicStar/PacketAdapters/P120/P649ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P120/P649OrdinaryGround.h"

namespace magicstar::packet_adapters {

// gophertunnel v1.35.0/649: #58 contains Dimension; uncached #174 has
// signed center coordinates and LE32 count with one heightmap. Use the
// original 649 writers and true ordinal palette, not the 662/671 air hash.
[[nodiscard]] inline P120ReadOnlyLeafProjection ProjectP2225P649ReadOnlyLeafSnapshot(
    std::uint32_t packetId, std::string_view body, std::string& output, P649TerrainNetworkIds publishedMode) {
    if (publishedMode != P649TerrainNetworkIds::PaletteOrdinals) return {};
    return detail::ProjectP2225P120ReadOnlyDimensionedLeafSnapshot<649, false, detail::P120UncachedOverworldSubChunkTarget>(
        packetId, body, output,
        [publishedMode](std::uint32_t id) { return ProjectP2225TerrainToP649WithOrdinaryGround(id, publishedMode); },
        [](std::string_view b, std::string& out, const auto& project) {
            return detail::ConvertP649LevelChunkWithProjection(b, out, project);
        },
        [](std::string_view b, std::string& out, const auto& project) {
            return detail::ConvertP120UncachedOverworldSubChunk(b, out, project);
        });
}

} // namespace magicstar::packet_adapters
