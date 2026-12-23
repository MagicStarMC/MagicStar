#pragma once

#include "MagicStar/PacketAdapters/P120/P630Terrain.h"
#include "MagicStar/PacketAdapters/P120/P120RemainingOrdinaryGround.h"

namespace magicstar::packet_adapters {

namespace detail {
using P630OrdinaryGroundAdapter =
    P120RemainingOrdinaryGroundAdapter<kP630OrdinaryGroundRows, true, true>;
} // namespace detail

// Opt in only for the actual mode already published to this connection.
[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP630WithOrdinaryGround(
    std::uint32_t sourceId, P630TerrainNetworkIds publishedMode) {
    return detail::P630OrdinaryGroundAdapter::Project(sourceId, publishedMode, ProjectP2225TerrainToP630);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP630WithOrdinaryGround(
    std::string_view body, std::string& output, P630TerrainNetworkIds publishedMode) {
    return detail::P630OrdinaryGroundAdapter::Convert(body, output, publishedMode, ProjectP2225TerrainToP630);
}

} // namespace magicstar::packet_adapters
