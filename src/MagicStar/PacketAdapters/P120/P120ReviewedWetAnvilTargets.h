#pragma once

#include <array>
#include <cstdint>

namespace magicstar::packet_adapters {

// Native 26.60.6 typed minecraft:anvil[minecraft:cardinal_direction="south"].
inline constexpr std::uint32_t kP2225ReviewedWetSouthAnvilHash = 0x8fcd7ca9U;

struct P120ReviewedWetAnvilTarget {
    std::uint32_t protocol;
    bool stateHashes;
    std::uint32_t undamagedSouthAnvil;
};

namespace detail {

// Independently pinned stock BDS and Cloudburst. Both 594 releases agree.
// The exact old state has damage=undamaged; in 589/594 only, its south
// direction is direction TAG_Int 0 rather than the cardinal TAG_String.
inline constexpr std::array<P120ReviewedWetAnvilTarget, 8> kP120ReviewedWetAnvilTargets{{
    {589U, false, 11032U},
    {594U, false, 11020U},
    {618U, true, 0xa3d59df1U},
    {622U, true, 0xa3d59df1U},
    {630U, true, 0xa3d59df1U},
    {649U, false, 11844U},
    {662U, true, 0xa3d59df1U},
    {671U, true, 0xa3d59df1U},
}};

} // namespace detail

// Data only for this one typed state, not a section, height or send proof.
// Verify the original primary slot and co-located native secondary source
// water (0x483b8b2a, liquid_depth TAG_Int 0) for every mapped position. The
// original collision and selection box are unchanged, from (.125,0,0) to
// (.875,1,1); stock light emission/dampening remains 0/3. Keep both layers.
// No other damage/facing, liquids, placement, use, reverse or item mapping.
[[nodiscard]] constexpr const P120ReviewedWetAnvilTarget* GetP120ReviewedWetAnvilTarget(
    std::uint32_t protocol, bool targetStateHashes) {
    for (const auto& target : detail::kP120ReviewedWetAnvilTargets)
        if (target.protocol == protocol && target.stateHashes == targetStateHashes) return &target;
    return nullptr;
}

[[nodiscard]] constexpr bool HasP120ReviewedWetAnvilTarget(
    std::uint32_t protocol, bool targetStateHashes) {
    return GetP120ReviewedWetAnvilTarget(protocol, targetStateHashes) != nullptr;
}

} // namespace magicstar::packet_adapters
