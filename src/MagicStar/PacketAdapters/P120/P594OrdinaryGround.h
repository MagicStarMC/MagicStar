#pragma once

#include "MagicStar/PacketAdapters/P120/P594Terrain.h"
#include "MagicStar/PacketAdapters/P120/P120RemainingOrdinaryGround.h"

namespace magicstar::packet_adapters {

namespace detail {
using P594OrdinaryGroundAdapter =
    P120RemainingOrdinaryGroundAdapter<kP594OrdinaryGroundRows, true, false>;
} // namespace detail

// Opt in only for the actual mode already published to this connection.
[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP594WithOrdinaryGround(
    std::uint32_t sourceId, P594TerrainNetworkIds publishedMode) {
    return detail::P594OrdinaryGroundAdapter::Project(sourceId, publishedMode, ProjectP2225TerrainToP594);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP594WithOrdinaryGround(
    std::string_view body, std::string& output, P594TerrainNetworkIds publishedMode) {
    return detail::P594OrdinaryGroundAdapter::Convert(body, output, publishedMode, ProjectP2225TerrainToP594);
}

} // namespace magicstar::packet_adapters
