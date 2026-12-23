#pragma once

#include <algorithm>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/P120OverworldSubChunk.h"
#include "MagicStar/PacketAdapters/P120/P120UndimensionedOverworldChunk.h"
#include "MagicStar/PacketAdapters/P120/P630Terrain.h"
#include "MagicStar/PacketAdapters/P120/P630WorldDirectories.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP630LevelChunkPacketId = 58;
inline constexpr std::uint32_t kP630SubChunkPacketId = 174;
inline constexpr std::uint32_t kP630SubChunkRequestPacketId = 175;

using P630LevelChunkForm = P120UndimensionedChunkForm;

// The independently pinned .50.03 profile agrees with this bounded tail.
static_assert(detail::HasP120SharedNumericBiomes(FindP630BiomeId));

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225LevelChunkToP630(
    std::string_view body, std::string& output, P630TerrainNetworkIds publishedMode,
    P630LevelChunkForm* form = nullptr) {
    if (publishedMode != P630TerrainNetworkIds::StateHashes &&
        publishedMode != P630TerrainNetworkIds::PaletteOrdinals) return P2225ChunkConversionStatus::Unsupported;
    return detail::ConvertP120UndimensionedOverworldChunk(body, output, [publishedMode](std::uint32_t id) {
        return ProjectP2225TerrainToP630(id, publishedMode);
    }, form);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225SubChunkToP630(
    std::string_view body, std::string& output, P630TerrainNetworkIds publishedMode) {
    if (publishedMode != P630TerrainNetworkIds::StateHashes &&
        publishedMode != P630TerrainNetworkIds::PaletteOrdinals) return P2225ChunkConversionStatus::Unsupported;
    return detail::ConvertP120UncachedOverworldSubChunk(body, output, [publishedMode](std::uint32_t source) {
        return ProjectP2225TerrainToP630(source, publishedMode);
    });
}

[[nodiscard]] inline bool ProjectP630SubChunkRequestToP2225(std::string_view frame, std::string& output) {
    return detail::ProjectP120OverworldSubChunkRequestToP2225(frame, output);
}

// Verified 630 radius update and chunk publisher for the uncached prefix.
// Publisher saves no positions here; active cache metadata stays unsupported.
[[nodiscard]] inline bool ProjectP2225P630ChunkControl(
    std::uint32_t packetId, std::string_view body, std::string& target) {
    return detail::ProjectP120UncachedChunkControl(packetId, body, target);
}

} // namespace magicstar::packet_adapters
