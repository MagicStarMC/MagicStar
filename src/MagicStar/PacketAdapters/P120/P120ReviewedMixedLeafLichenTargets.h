#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "MagicStar/PacketAdapters/P120/P120UnsupportedTerrainAir.h"

namespace magicstar::packet_adapters {

// Stock 26.60.6 glow_lichen with multi_face_direction_bits: TAG_Int = 1.
// This lookup does not validate the actual second-layer source water.
inline constexpr std::uint32_t kP2225ReviewedWetLichenMask1Hash = 0x2380cec4U;

struct P120ReviewedWetLichenMask1Target {
    std::uint32_t protocol;
    bool stateHashes;
    std::uint32_t lichenMask1;
};

inline constexpr std::size_t kP120ReviewedMixedDryLeafMaxSlots = 5U;
inline constexpr std::size_t kP120ReviewedMixedDryLeafMaxReferences = 6U;

namespace detail {

inline constexpr std::array<P120ReviewedWetLichenMask1Target, 8> kP120ReviewedWetLichenMask1Targets{{
    {589U, false, 8788U}, // Stock 1.20.0.01.
    {594U, false, 8769U}, // Both stock 1.20.11.01 and 1.20.15.01.
    {618U, true, kP2225ReviewedWetLichenMask1Hash},
    {622U, true, kP2225ReviewedWetLichenMask1Hash},
    {630U, true, kP2225ReviewedWetLichenMask1Hash},
    {649U, false, 9437U}, // Stock 1.20.61.01.
    {662U, true, kP2225ReviewedWetLichenMask1Hash},
    {671U, true, kP2225ReviewedWetLichenMask1Hash},
}};

// Narrow subset of the separately reviewed single-storage catalog. These
// names alone do not authorize changing a slot in a two-storage section.
inline constexpr std::array<std::uint32_t, kP120ReviewedMixedDryLeafMaxSlots> kP2225ReviewedMixedDryLeafHashes{{
    0x05645e28U, 0x834b5ffcU, 0xd98bf63cU, 0xdc273719U, 0xeb4347dcU,
}};
static_assert([] {
    for (const auto hash : kP2225ReviewedMixedDryLeafHashes)
        if (!IsP2225ReviewedLeafLitterForP120Air(hash)) return false;
    return true;
}());

} // namespace detail

[[nodiscard]] constexpr const P120ReviewedWetLichenMask1Target* GetP120ReviewedWetLichenMask1Target(
    std::uint32_t protocol, bool stateHashes) {
    for (const auto& target : detail::kP120ReviewedWetLichenMask1Targets)
        if (target.protocol == protocol && target.stateHashes == stateHashes) return &target;
    return nullptr;
}

[[nodiscard]] constexpr bool HasP120ReviewedWetLichenMask1Target(std::uint32_t protocol, bool stateHashes) {
    return GetP120ReviewedWetLichenMask1Target(protocol, stateHashes) != nullptr;
}

// Classification only. Every candidate source primary slot must be distinct
// and referenced, and its every reference must have real native AIR in the
// original second storage, within both packet limits. The delivery path must
// prove that first and retain all slot positions, even when output IDs match.
[[nodiscard]] constexpr bool IsP2225ReviewedMixedDryLeafLitterHash(std::uint32_t sourceHash) {
    for (const auto hash : detail::kP2225ReviewedMixedDryLeafHashes)
        if (sourceHash == hash) return true;
    return false;
}

} // namespace magicstar::packet_adapters
