#pragma once

#include "MagicStar/PacketAdapters/P120/P649Terrain.h"
#include "MagicStar/PacketAdapters/P120/P120RemainingOrdinaryGround.h"

namespace magicstar::packet_adapters {

namespace detail {
using P649OrdinaryGroundAdapter =
    P120RemainingOrdinaryGroundAdapter<kP649OrdinaryGroundRows, true, false>;
} // namespace detail

// Opt in only for the actual mode already published to this connection.
[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP649WithOrdinaryGround(
    std::uint32_t sourceId, P649TerrainNetworkIds publishedMode) {
    return detail::P649OrdinaryGroundAdapter::Project(sourceId, publishedMode, ProjectP2225TerrainToP649);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP649WithOrdinaryGround(
    std::string_view body, std::string& output, P649TerrainNetworkIds publishedMode) {
    return detail::P649OrdinaryGroundAdapter::Convert(body, output, publishedMode, ProjectP2225TerrainToP649);
}

} // namespace magicstar::packet_adapters
