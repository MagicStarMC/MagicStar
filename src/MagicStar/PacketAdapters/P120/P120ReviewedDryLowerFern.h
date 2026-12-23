#pragma once

#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P120/P120UnsupportedTerrainAir.h"

namespace magicstar::packet_adapters {

[[nodiscard]] constexpr bool HasP120ReviewedDryLowerFern(
    std::uint32_t targetProtocol, bool targetStateHashes) {
    if (targetProtocol == 589U || targetProtocol == 594U || targetProtocol == 649U) return !targetStateHashes;
    return targetStateHashes && (targetProtocol == 618U || targetProtocol == 622U ||
        targetProtocol == 630U || targetProtocol == 662U);
}

// Exact CC0 0281 inverse for the lower state only, in independently checked
// BDS/Cloudburst: 1.20.30.02/.40.01/.50.03/.71.01 hashes and
// .0.01/.11.01/.15.01/.61.01 ordinals (both 594 builds agree).
// Preserve upper_block_bit (Byte 0); never infer or create an upper cell.
// The read-only egress must first prove the complete native dry #174 section.
[[nodiscard]] constexpr std::optional<std::uint32_t> ProjectP2225ReviewedP120DryLowerFern(
    std::uint32_t sourceHash, std::uint32_t targetProtocol, bool targetStateHashes,
    P120ReviewedAirContext context, bool allowLowerFern = false) {
    if (!allowLowerFern || !HasP120ReviewedDryLowerFern(targetProtocol, targetStateHashes) ||
        sourceHash != 0xb811f6d2U || context.dimension != 0 || context.storageLayerIndex != 0 ||
        context.validatedStorageLayerCount != 1 || !context.verifiedNoBlockEntities)
        return std::nullopt;
    // double_plant[double_plant_type String=fern, upper_block_bit Byte=0]
    if (targetStateHashes) return 0xf8b175ccU;
    if (targetProtocol == 589U) return 8619U;
    if (targetProtocol == 594U) return 8600U;
    return 9238U; // 649 only, guarded by the exact mode above.
}

} // namespace magicstar::packet_adapters
