#pragma once

#include "MagicStar/PacketAdapters/P120/P120ReadOnlyLeafTerrain.h"
#include "MagicStar/PacketAdapters/P120/P671GroundDelivery.h"

namespace magicstar::packet_adapters {

using P671ReadOnlyLeafProjection = P120ReadOnlyLeafProjection;

// 671 keeps its reviewed equal/absent render-map rule. The experimental
// snapshot preflight still excludes its otherwise supported spawner tail.
[[nodiscard]] inline P671ReadOnlyLeafProjection ProjectP2225P671ReadOnlyLeafSnapshot(
    std::uint32_t packetId, std::string_view body, std::string& output,
    P671OrdinaryGroundNetworkIds publishedMode) {
    if (publishedMode != P671OrdinaryGroundNetworkIds::StateHashes) return {};
    return detail::ProjectP2225P120ReadOnlyHashedLeafSnapshot<671, detail::P671GroundSubChunkTarget>(
        packetId, body, output,
        [publishedMode](std::uint32_t id) { return detail::ProjectP671ReviewedExactTerrain(id, publishedMode); });
}

} // namespace magicstar::packet_adapters
