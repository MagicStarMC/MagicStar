#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P120/P120UnsupportedTerrainAir.h"

namespace magicstar::packet_adapters {
namespace detail {

struct P120ReviewedFlowerTarget {
    std::uint32_t protocol;
    bool stateHashes;
    std::uint32_t poppy;
    std::uint32_t dandelion;
};

// Actual BDS/Cloudburst wire encodings, not item IDs. The two migrations
// preserve red_flower[flower_type=poppy] and propertyless yellow_flower.
inline constexpr std::array<P120ReviewedFlowerTarget, 7> kP120ReviewedFlowerTargets{{
    {662U, true, 0x06a4b2aaU, 0x69783b20U},
    {649U, false, 6007U, 1045U},
    {630U, true, 0x06a4b2aaU, 0x69783b20U},
    {622U, true, 0x06a4b2aaU, 0x69783b20U},
    {618U, true, 0x06a4b2aaU, 0x69783b20U},
    {594U, false, 5483U, 1024U}, // Independently verified .11.01 and .15.01.
    {589U, false, 5492U, 1022U},
}};

[[nodiscard]] constexpr const P120ReviewedFlowerTarget* FindP120ReviewedFlowerTarget(
    std::uint32_t protocol, bool targetStateHashes) {
    for (const auto& target : kP120ReviewedFlowerTargets)
        if (target.protocol == protocol && target.stateHashes == targetStateHashes)
            return &target;
    return nullptr;
}

} // namespace detail

[[nodiscard]] constexpr bool HasP120ReviewedFlowers(
    std::uint32_t protocol, bool targetStateHashes) {
    return detail::FindP120ReviewedFlowerTarget(protocol, targetStateHashes) != nullptr;
}

// Explicit opt-in for an already validated dry Overworld snapshot. The
// sender must protect this generation against any world interactions.
// Not a global flower family converter, #21 rule, item ID or inverse route.
[[nodiscard]] constexpr std::optional<std::uint32_t> ProjectP2225ReviewedP120Flowers(
    std::uint32_t sourceHash, std::uint32_t protocol, bool targetStateHashes,
    P120ReviewedAirContext context, bool flowersOptIn) {
    if (!flowersOptIn || context.dimension != 0 || context.storageLayerIndex != 0 ||
        context.validatedStorageLayerCount != 1 || !context.verifiedNoBlockEntities)
        return std::nullopt;
    const auto* target = detail::FindP120ReviewedFlowerTarget(protocol, targetStateHashes);
    if (!target) return std::nullopt;
    switch (sourceHash) {
    case 0xcbba29f2U: return target->poppy;
    case 0x8e0be318U: return target->dandelion;
    default: return std::nullopt;
    }
}

} // namespace magicstar::packet_adapters
