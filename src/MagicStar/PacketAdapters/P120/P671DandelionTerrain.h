#pragma once

#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P120/P671OrdinaryGround.h"

namespace magicstar::packet_adapters {

// Mojang's 1.21.20 rename and migration 0291 preserve the single
// propertyless state, unlike any visual-only approximation. This row is
// only for 2225 -> 671 outbound hashed terrain, not items or client input.
[[nodiscard]] constexpr std::optional<std::uint32_t> ProjectP2225DandelionTerrainToP671(
    std::uint32_t sourceHash, P671OrdinaryGroundNetworkIds publishedMode) {
    if (publishedMode != P671OrdinaryGroundNetworkIds::StateHashes ||
        sourceHash != 0x8e0be318U)
        return std::nullopt;
    return 0x69783b20U;
}

} // namespace magicstar::packet_adapters
