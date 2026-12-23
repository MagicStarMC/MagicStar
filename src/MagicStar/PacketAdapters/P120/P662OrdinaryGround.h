#pragma once

#include "MagicStar/PacketAdapters/P120/P662Terrain.h"
#include "MagicStar/PacketAdapters/P120/P120RemainingOrdinaryGround.h"

namespace magicstar::packet_adapters {

// Preserve the hash-only 662 contract; the ordinal proof is not a wire mode.
enum class P662OrdinaryGroundNetworkIds { PaletteOrdinals, StateHashes };

namespace detail {
using P662OrdinaryGroundAdapter =
    P120RemainingOrdinaryGroundAdapter<kP662OrdinaryGroundRows, false, true>;

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP662StrictForOrdinaryGround(
    std::uint32_t sourceId, P662OrdinaryGroundNetworkIds) {
    return ProjectP2225TerrainToP662(sourceId);
}
} // namespace detail

// Opt in only for the actual mode already published to this connection.
[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP662WithOrdinaryGround(
    std::uint32_t sourceId, P662OrdinaryGroundNetworkIds publishedMode) {
    return detail::P662OrdinaryGroundAdapter::Project(sourceId, publishedMode, detail::ProjectP662StrictForOrdinaryGround);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP662WithOrdinaryGround(
    std::string_view body, std::string& output, P662OrdinaryGroundNetworkIds publishedMode) {
    return detail::P662OrdinaryGroundAdapter::Convert(body, output, publishedMode, detail::ProjectP662StrictForOrdinaryGround);
}

} // namespace magicstar::packet_adapters
