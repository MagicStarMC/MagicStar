#pragma once

#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P120/P120UnsupportedTerrainAir.h"

namespace magicstar::packet_adapters {

// Separate 662-only display opt-in. The caller must prove the complete
// native snapshot, and validate and protect the same read-only generation
// before sending a replacement. No reverse, item, #21 or interaction use.
[[nodiscard]] constexpr std::optional<std::uint32_t> ProjectP2225ReviewedP662ShortGrassAir(
    std::uint32_t sourceHash, std::uint32_t targetProtocol, bool targetStateHashes,
    P120ReviewedAirContext context, bool shortGrassAirOptIn) {
    if (!shortGrassAirOptIn || targetProtocol != 662U || !targetStateHashes ||
        sourceHash != 0xa88e6325U || context.dimension != 0 ||
        context.storageLayerIndex != 0 || context.validatedStorageLayerCount != 1 ||
        !context.verifiedNoBlockEntities)
        return std::nullopt;
    return GetP120ReviewedAirNetworkId(targetProtocol, targetStateHashes);
}

} // namespace magicstar::packet_adapters
