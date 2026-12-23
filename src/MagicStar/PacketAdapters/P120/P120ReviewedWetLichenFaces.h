#pragma once

#include <array>
#include <cstdint>

namespace magicstar::packet_adapters::detail {

// Exact typed glow_lichen(multi_face_direction_bits: Int) from the
// pinned 26.60.6 and old local catalogues. These are not general lichen
// aliases: the bounded requested reply must prove every real water pair.
inline constexpr std::uint32_t kP2225WetLichenMask2 = 0x1882b6afU;
inline constexpr std::uint32_t kP2225WetLichenMask8 = 0x02868685U;

struct P120WetLichenFacesTarget {
    std::uint32_t protocol;
    bool hashes;
    std::uint32_t face2, face8;
};
inline constexpr std::array<P120WetLichenFacesTarget, 8> kP120WetLichenFacesTargets{{
    {589U, false, 8789U, 8795U},
    {594U, false, 8770U, 8776U},
    {618U, true, kP2225WetLichenMask2, kP2225WetLichenMask8},
    {622U, true, kP2225WetLichenMask2, kP2225WetLichenMask8},
    {630U, true, kP2225WetLichenMask2, kP2225WetLichenMask8},
    {649U, false, 9438U, 9444U},
    {662U, true, kP2225WetLichenMask2, kP2225WetLichenMask8},
    {671U, true, kP2225WetLichenMask2, kP2225WetLichenMask8},
}};
[[nodiscard]] constexpr const P120WetLichenFacesTarget* P120WetLichenFacesFor(
    std::uint32_t protocol, bool hashes) {
    for (const auto& old : kP120WetLichenFacesTargets)
        if (old.protocol == protocol && old.hashes == hashes) return &old;
    return nullptr;
}

} // namespace magicstar::packet_adapters::detail
