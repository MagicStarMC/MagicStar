#pragma once

#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P120/P120UnsupportedTerrainAir.h"

namespace magicstar::packet_adapters {

// This is a display-only alternative after exact native projection failed.
// The 671 creative catalogs pin tallgrass[tall] and tallgrass[fern], not
// the other historical tallgrass states that share their textures. There
// is no proof of equivalent use or drops. The caller must explicitly opt in
// and guard the same authenticated generation against world interactions.
// Do not call this for standalone #21, inventory, or any client action.
[[nodiscard]] constexpr std::optional<std::uint32_t> ProjectP2225ReviewedP671PlantDisplay(
    std::uint32_t sourceHash, std::uint32_t targetProtocol, bool targetStateHashes,
    P120ReviewedAirContext context) {
    if (targetProtocol != 671U || !targetStateHashes || context.dimension != 0 ||
        context.storageLayerIndex != 0 || context.validatedStorageLayerCount != 1 ||
        !context.verifiedNoBlockEntities)
        return std::nullopt;

    switch (sourceHash) {
    case 0xa88e6325U: return 0xf2b5e94aU; // short_grass -> tallgrass[tall]
    case 0xbbab0b0aU: return 0x33dc77e8U; // fern -> tallgrass[fern]
    default: return std::nullopt;
    }
}

} // namespace magicstar::packet_adapters
