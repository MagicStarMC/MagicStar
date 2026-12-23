#pragma once

#include "MagicStar/PacketAdapters/P120/P120OverworldSubChunk.h"
#include "MagicStar/PacketAdapters/P120/P120UndimensionedOverworldChunk.h"
#include "MagicStar/PacketAdapters/P120/P618BootstrapData.h"
#include "MagicStar/PacketAdapters/P120/P618Terrain.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP618LevelChunkPacketId = 58;
inline constexpr std::uint32_t kP618SubChunkPacketId = 174;
inline constexpr std::uint32_t kP618SubChunkRequestPacketId = 175;
using P618LevelChunkForm = P120UndimensionedChunkForm;

static_assert(detail::HasP120SharedNumericBiomes(FindP618BiomeId));

[[nodiscard]] constexpr bool IsP618TerrainBootstrapPacket(std::uint32_t id) {
    switch (id) {
    case 21: case kP618LevelChunkPacketId: case 70: case 121: case kP618SubChunkPacketId: return true;
    default: return false;
    }
}

// Independent .30.02 palette. The pinned 618 Go and PMMP codecs and
// Dragonfly v9 storage agree with the shared legacy envelope, not its IDs.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225LevelChunkToP618(
    std::string_view body, std::string& output, P618TerrainNetworkIds publishedMode,
    P618LevelChunkForm* form = nullptr) {
    if (publishedMode != P618TerrainNetworkIds::StateHashes &&
        publishedMode != P618TerrainNetworkIds::PaletteOrdinals) return P2225ChunkConversionStatus::Unsupported;
    return detail::ConvertP120UndimensionedOverworldChunk(body, output, [publishedMode](std::uint32_t id) {
        return ProjectP2225TerrainToP618(id, publishedMode);
    }, form);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225SubChunkToP618(
    std::string_view body, std::string& output, P618TerrainNetworkIds publishedMode) {
    if (publishedMode != P618TerrainNetworkIds::StateHashes &&
        publishedMode != P618TerrainNetworkIds::PaletteOrdinals) return P2225ChunkConversionStatus::Unsupported;
    return detail::ConvertP120UncachedOverworldSubChunk(body, output, [publishedMode](std::uint32_t id) {
        return ProjectP2225TerrainToP618(id, publishedMode);
    });
}

[[nodiscard]] inline bool ProjectP618SubChunkRequestToP2225(std::string_view frame, std::string& output) {
    return detail::ProjectP120OverworldSubChunkRequestToP2225(frame, output);
}

[[nodiscard]] inline bool IsP618PrimaryChunkRadiusRequest(std::string_view frame) {
    return detail::IsP120PrimaryChunkRadiusRequest(frame);
}

[[nodiscard]] inline P2225ChunkConversionStatus ProjectP2225TerrainBootstrapToP618(
    std::uint32_t id, std::string_view body, std::string& output, P618TerrainNetworkIds publishedMode,
    P618LevelChunkForm* form = nullptr) {
    using Status = P2225ChunkConversionStatus;
    if (publishedMode != P618TerrainNetworkIds::StateHashes &&
        publishedMode != P618TerrainNetworkIds::PaletteOrdinals) return Status::Unsupported;
    if (id == kP618LevelChunkPacketId) return ConvertP2225LevelChunkToP618(body, output, publishedMode, form);
    if (id == kP618SubChunkPacketId) return ConvertP2225SubChunkToP618(body, output, publishedMode);
    if (id == 21) return detail::ProjectP120UndimensionedOverworldBlockUpdate(body, output,
        [publishedMode](std::string_view source, std::string& target) {
            return ConvertP2225BlockUpdateToP618(source, target, publishedMode);
        });
    return detail::ProjectP120UncachedChunkControl(id, body, output) ? Status::Converted : Status::Unsupported;
}

} // namespace magicstar::packet_adapters
