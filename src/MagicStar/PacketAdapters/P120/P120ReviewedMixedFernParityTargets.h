#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P120/P120ReadOnlyPlantTargets.h"

namespace magicstar::packet_adapters {

// Native 26.60.6 exact states. Only the down-facing small and medium buds
// were reviewed for this separate early-protocol dry-storage preview.
inline constexpr std::uint32_t kP2225ReviewedEarlySmallAmethystDownHash = 0xf46c70deU;
inline constexpr std::uint32_t kP2225ReviewedEarlyMediumAmethystDownHash = 0x884c2e7fU;
inline constexpr std::uint32_t kP2225ReviewedMixedSmallFernHash = 0xbbab0b0aU;

struct P120ReviewedEarlyMixedFernTarget {
    std::uint32_t protocol;
    bool stateHashes;
    std::uint32_t canonicalFern;
    std::uint32_t smallAmethystDown;
    std::uint32_t mediumAmethystDown;
};

namespace detail {
inline constexpr std::array<P120ReviewedEarlyMixedFernTarget, 2> kP120ReviewedEarlyMixedFernTargets{{
    {589U, false, 2049U, 1023U, 6677U}, // Stock 1.20.0.01.
    {594U, false, 2038U, 1026U, 6670U}, // Stock 1.20.11.01 and 1.20.15.01.
}};
static_assert([] {
    for (const auto& target : kP120ReviewedEarlyMixedFernTargets) {
        const auto* old = FindP120ReviewedPlantTarget(target.protocol, target.stateHashes);
        if (!old || old->fern != target.canonicalFern) return false;
    }
    return true;
}());
} // namespace detail

// Data only. Fern is a read-only display rule on true-air-backed primary
// cells; the two exact bud IDs require their own complete dry-storage proof.
[[nodiscard]] constexpr const P120ReviewedEarlyMixedFernTarget* GetP120ReviewedEarlyMixedFernTarget(
    std::uint32_t protocol, bool stateHashes) {
    for (const auto& target : detail::kP120ReviewedEarlyMixedFernTargets)
        if (target.protocol == protocol && target.stateHashes == stateHashes) return &target;
    return nullptr;
}

[[nodiscard]] constexpr bool HasP120ReviewedEarlyMixedFernTarget(std::uint32_t protocol, bool stateHashes) {
    return GetP120ReviewedEarlyMixedFernTarget(protocol, stateHashes) != nullptr;
}

// P662 does not inherit an old fern visual/atlas attestation. This is only
// the stock target AIR datum for its separate, explicitly opted-in preview.
// The caller must prove the actual source fern slot and every original
// second-layer AIR reference, and preserve all original water cells.
[[nodiscard]] constexpr std::optional<std::uint32_t> GetP662ReviewedMixedSmallFernAirTarget(
    std::uint32_t protocol, bool stateHashes) {
    if (protocol != 662U || !stateHashes) return std::nullopt;
    return GetP120ReviewedAirNetworkId(protocol, stateHashes);
}

} // namespace magicstar::packet_adapters
