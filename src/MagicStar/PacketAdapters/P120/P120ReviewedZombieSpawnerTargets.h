#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace magicstar::packet_adapters {
namespace detail {

inline constexpr std::uint32_t kP2225ReviewedZombieSpawnerBlockHash = 0x9a135c33U;

struct P120ReviewedZombieSpawnerTarget {
    std::uint32_t protocol;
    bool stateHashes;
    std::uint32_t blockNetworkId;
};

// Stock BDS typed palette and independent Cloudburst pins. Both 594 stock
// atlases agree. The mode must be the actual target's published mode.
inline constexpr std::array<P120ReviewedZombieSpawnerTarget, 7> kP120ReviewedZombieSpawnerTargets{{
    {589U, false, 1126U},
    {594U, false, 1130U},
    {618U, true, 0x9a135c33U},
    {622U, true, 0x9a135c33U},
    {630U, true, 0x9a135c33U},
    {649U, false, 1154U},
    {662U, true, 0x9a135c33U},
}};

[[nodiscard]] constexpr const P120ReviewedZombieSpawnerTarget* FindP120ReviewedZombieSpawnerTarget(
    std::uint32_t protocol, bool targetStateHashes) {
    for (const auto& target : kP120ReviewedZombieSpawnerTargets)
        if (target.protocol == protocol && target.stateHashes == targetStateHashes) return &target;
    return nullptr;
}

} // namespace detail

[[nodiscard]] constexpr bool HasP120ReviewedZombieSpawner(
    std::uint32_t protocol, bool targetStateHashes) {
    return detail::FindP120ReviewedZombieSpawnerTarget(protocol, targetStateHashes) != nullptr;
}

// Pure catalog for the one already-validated, original zombie spawner.
// nativeBlockHash is the primary block at the record's verified original
// position. The caller must prove the whole NBT shape, genuine chunk and
// its protected read-only delivery. This neither parses nor rewrites NBT,
// authorizes a send, nor replaces the separate 671 implementation.
[[nodiscard]] constexpr std::optional<std::uint32_t> ProjectP2225ReviewedP120ZombieSpawnerBlock(
    std::uint32_t nativeBlockHash, std::string_view nativeActor, std::uint32_t protocol,
    bool targetStateHashes) {
    if (nativeBlockHash != detail::kP2225ReviewedZombieSpawnerBlockHash || nativeActor != "minecraft:zombie")
        return std::nullopt;
    const auto* target = detail::FindP120ReviewedZombieSpawnerTarget(protocol, targetStateHashes);
    if (!target) return std::nullopt;
    return target->blockNetworkId;
}

} // namespace magicstar::packet_adapters
