#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P120/P120UnsupportedTerrainAir.h"

namespace magicstar::packet_adapters {
namespace detail {

struct P120ReviewedNaturalTarget {
    std::uint32_t protocol;
    bool stateHashes;
    std::array<std::uint32_t, 3> leaves; // spruce, birch, oak
    std::optional<std::uint32_t> grass;
};

// Actual BDS/Cloudburst encodings of the 0261 split and rename. Even where
// the hash values agree, only these individually checked versions apply.
inline constexpr std::array<P120ReviewedNaturalTarget, 6> kP120ReviewedNaturalTargets{{
    {649U, false, {11254U, 11255U, 11253U}, 12192U},
    {630U, true, {0x44341553U, 0x6f1299a0U, 0x33b7aae9U}, 0x91d0b284U},
    {622U, true, {0x44341553U, 0x6f1299a0U, 0x33b7aae9U}, std::nullopt},
    {618U, true, {0x44341553U, 0x6f1299a0U, 0x33b7aae9U}, std::nullopt},
    {594U, false, {10457U, 10458U, 10456U}, std::nullopt}, // Both .11 and .15.
    {589U, false, {10473U, 10474U, 10472U}, std::nullopt},
}};

[[nodiscard]] constexpr const P120ReviewedNaturalTarget* FindP120ReviewedNaturalTarget(
    std::uint32_t protocol, bool targetStateHashes) {
    for (const auto& target : kP120ReviewedNaturalTargets)
        if (target.protocol == protocol && target.stateHashes == targetStateHashes)
            return &target;
    return nullptr;
}

} // namespace detail

[[nodiscard]] constexpr bool HasP120ReviewedEarlyNaturalTerrain(
    std::uint32_t protocol, bool targetStateHashes) {
    return detail::FindP120ReviewedNaturalTarget(protocol, targetStateHashes) != nullptr;
}

// Explicitly enabled outbound read-only terrain only. The caller validates
// the whole native snapshot and protects the same generation from actions.
// Both typed Byte flags are 0 in every reviewed source/target leaf row.
// This is not an air alias, standalone #21 rule, or reverse/item mapping.
[[nodiscard]] constexpr std::optional<std::uint32_t> ProjectP2225ReviewedP120EarlyNaturalTerrain(
    std::uint32_t sourceHash, std::uint32_t targetProtocol, bool targetStateHashes,
    P120ReviewedAirContext context, bool nativeTerrainOptIn) {
    if (!nativeTerrainOptIn || context.dimension != 0 || context.storageLayerIndex != 0 ||
        context.validatedStorageLayerCount != 1 || !context.verifiedNoBlockEntities)
        return std::nullopt;
    const auto* target = detail::FindP120ReviewedNaturalTarget(targetProtocol, targetStateHashes);
    if (!target) return std::nullopt;
    switch (sourceHash) {
    case 0x53ba17b3U: return target->leaves[0]; // spruce_leaves
    case 0x67bdede8U: return target->leaves[1]; // birch_leaves
    case 0x7dcef1fdU: return target->leaves[2]; // oak_leaves
    case 0xde3128b4U: return target->grass;     // grass_block, only 630/649
    default: return std::nullopt;
    }
}

} // namespace magicstar::packet_adapters
