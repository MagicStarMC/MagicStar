#pragma once

#include "MagicStar/PacketAdapters/P120/P120OrdinaryGroundDelivery.h"
#include "MagicStar/PacketAdapters/P120/P120ReadOnlyLeafTerrain.h"

namespace magicstar::packet_adapters {

// gophertunnel v1.36.0/25a6403c: dimensioned #58, fixed-count uncached
// #174 and a single heightmap. Keep the existing 662 rule: the second
// native map must be absent. No 671 fern or spawner rule is consulted.
[[nodiscard]] inline P120ReadOnlyLeafProjection ProjectP2225P662ReadOnlyLeafSnapshot(
    std::uint32_t packetId, std::string_view body, std::string& output,
    P662OrdinaryGroundNetworkIds publishedMode) {
    if (publishedMode != P662OrdinaryGroundNetworkIds::StateHashes) return {};
    return detail::ProjectP2225P120ReadOnlyHashedLeafSnapshot<662, detail::P662GroundSubChunkTarget>(
        packetId, body, output,
        [publishedMode](std::uint32_t id) { return ProjectP2225TerrainToP662WithOrdinaryGround(id, publishedMode); });
}

} // namespace magicstar::packet_adapters
