#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225InitialWorldToP2168.h"
#include "MagicStar/PacketAdapters/P2225/P2225BlockUpdateConversion.h"
#include "MagicStar/PacketAdapters/P2225/P2225ChunkConversion.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool PrepareP2168TerrainEgress(
    std::uint32_t packet_id, std::string_view body, std::string& output) {
  using ChunkStatus = P2225ChunkConversionStatus;
  switch (packet_id) {
    case 21:   // UpdateBlock
    case 110:  // UpdateBlockSynced
    case 172:  // UpdateSubChunkBlocks
      return ConvertP2225BlockUpdateToP2168(packet_id, body, output) == ChunkStatus::Converted;
    case 58:  // LevelChunk
      return ConvertP2225LevelChunkToP2168(body, output) == ChunkStatus::Converted;
    case 174:  // SubChunk
      return ConvertP2225SubChunkToP2168(body, output) == ChunkStatus::Converted;
    case 180:  // DimensionData
      return convertP2225DimensionDataToP2168(body, output) == DimensionData2168Status::Converted;
    default:
      return false;
  }
}

}  // namespace magicstar::packet_adapters
