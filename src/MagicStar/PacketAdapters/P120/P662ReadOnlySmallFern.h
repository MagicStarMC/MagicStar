#pragma once

#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P120/P120UnsupportedTerrainAir.h"

namespace magicstar::packet_adapters {

[[nodiscard]] constexpr bool HasP662ReviewedSmallFern(
    std::uint32_t targetProtocol, bool targetStateHashes) {
    return targetProtocol == 662U && targetStateHashes;
}

// Independent, default-off 662 display-only decision. The caller must prove
// the complete dry native #174 and keep the same-generation connection
// read-only before sending any replacement. Not old fern geometry, a
// large-fern alias, a wet storage projection, an item, a #21, or an inverse.
[[nodiscard]] constexpr std::optional<std::uint32_t> ProjectP2225ReviewedP662SmallFernAir(
    std::uint32_t sourceHash, std::uint32_t targetProtocol, bool targetStateHashes,
    P120ReviewedAirContext context, bool hideSmallFernOptIn = false) {
    if (!hideSmallFernOptIn || !HasP662ReviewedSmallFern(targetProtocol, targetStateHashes) ||
        sourceHash != 0xbbab0b0aU || context.dimension != 0 || context.storageLayerIndex != 0 ||
        context.validatedStorageLayerCount != 1 || !context.verifiedNoBlockEntities)
        return std::nullopt;
    return GetP120ReviewedAirNetworkId(targetProtocol, targetStateHashes);
}

} // namespace magicstar::packet_adapters
