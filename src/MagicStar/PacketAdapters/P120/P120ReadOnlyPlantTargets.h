#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P120/P120UnsupportedTerrainAir.h"

namespace magicstar::packet_adapters {
namespace detail {
struct P120ReviewedPlantTarget {
    std::uint32_t protocol;
    bool stateHashes;
    std::uint32_t tall;
    std::uint32_t fern;
};

// Stock tallgrass[tall] and tallgrass[fern] in each published wire mode.
// 662 is intentionally unlisted: its official sample lacks these atlas
// entries. 671 continues to use its dedicated, separately reviewed helper.
inline constexpr std::array<P120ReviewedPlantTarget, 6> kP120ReviewedPlantTargets{{
    {649U, false, 2388U, 2389U}, // 1.20.61.01 native ordinals
    {630U, true, 0xf2b5e94aU, 0x33dc77e8U}, // 1.20.50.03 native hashes
    {622U, true, 0xf2b5e94aU, 0x33dc77e8U}, // 1.20.40.01 native hashes
    {618U, true, 0xf2b5e94aU, 0x33dc77e8U}, // 1.20.30.02 native hashes
    {594U, false, 2037U, 2038U}, // 1.20.11.01 and 1.20.15.01 native ordinals
    {589U, false, 2048U, 2049U}, // 1.20.0.01 native ordinals
}};

[[nodiscard]] constexpr const P120ReviewedPlantTarget* FindP120ReviewedPlantTarget(
    std::uint32_t protocol, bool targetStateHashes) {
    for (const auto& target : kP120ReviewedPlantTargets)
        if (target.protocol == protocol && target.stateHashes == targetStateHashes)
            return &target;
    return nullptr;
}
} // namespace detail

[[nodiscard]] constexpr bool HasP120ReviewedPlantTarget(
    std::uint32_t protocol, bool targetStateHashes) {
    return detail::FindP120ReviewedPlantTarget(protocol, targetStateHashes) != nullptr;
}

// Optional outbound display only. A caller must verify the complete game
// payload and arm same-generation read-only protection in advance. This
// neither changes the exact mapper nor describes an inverse/item mapping.
[[nodiscard]] constexpr std::optional<std::uint32_t> ProjectP2225ReviewedP120PlantDisplay(
    std::uint32_t sourceHash, std::uint32_t targetProtocol, bool targetStateHashes,
    P120ReviewedAirContext context) {
    if (context.dimension != 0 || context.storageLayerIndex != 0 ||
        context.validatedStorageLayerCount != 1 || !context.verifiedNoBlockEntities)
        return std::nullopt;
    const auto* target = detail::FindP120ReviewedPlantTarget(targetProtocol, targetStateHashes);
    if (!target) return std::nullopt;
    switch (sourceHash) {
    case 0xa88e6325U: return target->tall;
    case 0xbbab0b0aU: return target->fern;
    default: return std::nullopt;
    }
}
} // namespace magicstar::packet_adapters
