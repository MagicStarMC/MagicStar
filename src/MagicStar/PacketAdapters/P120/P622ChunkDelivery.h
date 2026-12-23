#pragma once

#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/PacketAdapters/P120/P120OverworldSubChunk.h"
#include "MagicStar/PacketAdapters/P120/P120UndimensionedOverworldChunk.h"
#include "MagicStar/PacketAdapters/P120/P622Terrain.h"
#include "MagicStar/PacketAdapters/P120/P622WorldDirectories.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP622LevelChunkPacketId = 58;
inline constexpr std::uint32_t kP622SubChunkPacketId = 174;
inline constexpr std::uint32_t kP622SubChunkRequestPacketId = 175;
using P622LevelChunkForm = P120UndimensionedChunkForm;

// Independent .40.01 / PocketMine 5.7.0 numeric table, not a 630 palette.
static_assert(detail::HasP120SharedNumericBiomes(FindP622BiomeId));

[[nodiscard]] constexpr bool IsP622TerrainBootstrapPacket(std::uint32_t id) {
    switch (id) {
    case 21: case kP622LevelChunkPacketId: case 70: case 121: case kP622SubChunkPacketId: return true;
    default: return false;
    }
}

// 622 old optional requests have no LevelChunk dimension field, though #174
// and #175 retain one. World mode is read from the sent 622 StartGame, never
// inferred from each packet or replaced with a different version's palette.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225LevelChunkToP622(
    std::string_view body, std::string& output, P622TerrainNetworkIds publishedMode,
    P622LevelChunkForm* form = nullptr) {
    if (publishedMode != P622TerrainNetworkIds::StateHashes &&
        publishedMode != P622TerrainNetworkIds::PaletteOrdinals) return P2225ChunkConversionStatus::Unsupported;
    return detail::ConvertP120UndimensionedOverworldChunk(body, output, [publishedMode](std::uint32_t id) {
        return ProjectP2225TerrainToP622(id, publishedMode);
    }, form);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225SubChunkToP622(
    std::string_view body, std::string& output, P622TerrainNetworkIds publishedMode) {
    using Status = P2225ChunkConversionStatus;
    if (publishedMode != P622TerrainNetworkIds::StateHashes &&
        publishedMode != P622TerrainNetworkIds::PaletteOrdinals) return Status::Unsupported;
    return detail::ConvertP120UncachedOverworldSubChunk(body, output, [publishedMode](std::uint32_t id) {
        return ProjectP2225TerrainToP622(id, publishedMode);
    });
}

[[nodiscard]] inline bool ProjectP622SubChunkRequestToP2225(std::string_view frame, std::string& output) {
    return detail::ProjectP120OverworldSubChunkRequestToP2225(frame, output);
}

// PocketMine's pinned 622 #69 reads MaxRadius as a raw U8. Do not try a
// second encoding or override the native BDS radius/rate checks.
[[nodiscard]] inline bool IsP622PrimaryChunkRadiusRequest(std::string_view frame) {
    return detail::IsP120PrimaryChunkRadiusRequest(frame);
}

[[nodiscard]] inline P2225ChunkConversionStatus ProjectP2225TerrainBootstrapToP622(
    std::uint32_t id, std::string_view body, std::string& output, P622TerrainNetworkIds publishedMode,
    P622LevelChunkForm* form = nullptr) {
    using Status = P2225ChunkConversionStatus;
    if (publishedMode != P622TerrainNetworkIds::StateHashes &&
        publishedMode != P622TerrainNetworkIds::PaletteOrdinals) return Status::Unsupported;
    if (id == kP622LevelChunkPacketId) return ConvertP2225LevelChunkToP622(body, output, publishedMode, form);
    if (id == kP622SubChunkPacketId) return ConvertP2225SubChunkToP622(body, output, publishedMode);
    if (id == 21) return detail::ProjectP120UndimensionedOverworldBlockUpdate(body, output,
        [publishedMode](std::string_view source, std::string& target) {
            return ConvertP2225BlockUpdateToP622(source, target, publishedMode);
        });
    return detail::ProjectP120UncachedChunkControl(id, body, output) ? Status::Converted : Status::Unsupported;
}

} // namespace magicstar::packet_adapters
