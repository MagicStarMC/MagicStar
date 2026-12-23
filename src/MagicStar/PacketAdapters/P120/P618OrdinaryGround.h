#pragma once

#include "MagicStar/PacketAdapters/P120/P618Terrain.h"
#include "MagicStar/PacketAdapters/P120/P120RemainingOrdinaryGround.h"

namespace magicstar::packet_adapters {

namespace detail {
using P618OrdinaryGroundAdapter =
    P120RemainingOrdinaryGroundAdapter<kP618OrdinaryGroundRows, true, true>;
} // namespace detail

// Opt in only for the actual mode already published to this connection.
[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP618WithOrdinaryGround(
    std::uint32_t sourceId, P618TerrainNetworkIds publishedMode) {
    return detail::P618OrdinaryGroundAdapter::Project(sourceId, publishedMode, ProjectP2225TerrainToP618);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP618WithOrdinaryGround(
    std::string_view body, std::string& output, P618TerrainNetworkIds publishedMode) {
    return detail::P618OrdinaryGroundAdapter::Convert(body, output, publishedMode, ProjectP2225TerrainToP618);
}

} // namespace magicstar::packet_adapters
