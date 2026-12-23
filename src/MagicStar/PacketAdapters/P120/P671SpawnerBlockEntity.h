#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/Common/NetworkSubChunkView.h"
#include "MagicStar/PacketAdapters/P120/P671ActorDirectory.h"
#include "MagicStar/PacketAdapters/P120/P671OrdinaryGround.h"

namespace magicstar::packet_adapters {
namespace detail {

// Borrowed from the validated original root, never from the rewritten
// output. The caller still checks the actual target family and ID.
struct P120ReviewedSpawnerObservation {
    std::uint32_t nativeBlockHash{};
    std::string_view nativeActor;
};

// The same validated palette walker counts actual references, including
// all slots. Deliberately leave only the real spawner hash unmapped: its
// diagnostics must identify exactly one slot with exactly one live voxel.
// Nothing from this check is forwarded.
[[nodiscard]] inline bool P671HasUniqueStrictSpawnerVoxel(const NetworkSubChunkView& storage) {
    constexpr std::uint32_t spawner = 0x9a135c33U;
    if (storage.layerCount() != 1) return false;
    std::string ignored;
    NetworkSubChunkRewriteDiagnostics proof;
    const bool complete = storage.rewritePalettes([](std::uint32_t id) -> std::optional<std::uint32_t> {
        if (id == spawner) return std::nullopt;
        return id;
    }, ignored, &proof);
    return !complete && proof.failure == NetworkSubChunkRewriteFailure::MappingUnavailable &&
        proof.layerIndex == 0 && proof.sourceId == spawner && proof.failedSlots == 1 &&
        proof.referencedFailedSlots == 1 && proof.referencedVoxelCount == 1;
}

enum P671SpawnerField : std::size_t {
    SpawnerVersion, SpawnerId, SpawnerX, SpawnerY, SpawnerZ, SpawnerEntity,
    SpawnerWidth, SpawnerHeight, SpawnerScale, SpawnerDelay, SpawnerMinDelay,
    SpawnerMaxDelay, SpawnerCount, SpawnerNearby, SpawnerPlayerRange, SpawnerRange,
};

struct P671SpawnerTag {
    std::string_view name;
    std::uint8_t type;
};

inline constexpr std::array<P671SpawnerTag, 16> kP671SpawnerTags{{
    {"BlockEntityVersion", 3}, {"id", 8}, {"x", 3}, {"y", 3}, {"z", 3},
    {"EntityIdentifier", 8}, {"DisplayEntityWidth", 5}, {"DisplayEntityHeight", 5},
    {"DisplayEntityScale", 5}, {"Delay", 2}, {"MinSpawnDelay", 2}, {"MaxSpawnDelay", 2},
    {"SpawnCount", 2}, {"MaxNearbyEntities", 2}, {"RequiredPlayerRange", 2}, {"SpawnRange", 2}
}};

[[nodiscard]] constexpr std::int32_t FloorP671SpawnerToSection(std::int32_t coordinate) {
    return coordinate / 16 - (coordinate < 0 && (coordinate % 16) != 0 ? 1 : 0);
}

[[nodiscard]] constexpr bool IsP671OrdinarySpawnerActor(std::string_view name) {
    constexpr std::array<std::string_view, 7> types{
        "minecraft:blaze", "minecraft:cave_spider", "minecraft:magma_cube",
        "minecraft:silverfish", "minecraft:skeleton", "minecraft:spider", "minecraft:zombie"};
    const auto* known = FindP671ActorIdentity(name);
    return known && known->has_spawn_egg && std::find(types.begin(), types.end(), name) != types.end();
}

} // namespace detail

// Outbound-only, one ordinary stock overworld spawner record, on the actual
// native v9 storage at its position. Caller owns the original #174 framing,
// cache and height-map checks, world identity and authorization.
// The 671-capable Geyser's native-client sender at fc529a661cc85655ef95e72cc96caa20d5f08218
// preserves all seven timing shorts and three display floats. PocketMine-MP
// 5.15.0 also emits the vanilla identity and position without a movable
// marker. Only the modern, zero-valued BlockEntityVersion is omitted.
[[nodiscard]] inline bool ProjectP2225MobSpawnerForP671(
    std::string_view root, const NetworkSubChunkView& nativeStorage,
    const std::array<std::int32_t, 3>& section, std::int32_t dimension,
    P671OrdinaryGroundNetworkIds publishedMode, std::string& output,
    detail::P120ReviewedSpawnerObservation* observed = nullptr) {
    using namespace detail;
    constexpr std::uint32_t kMobSpawnerHash = 0x9a135c33U; // exact typed 2225/671 state
    constexpr std::uint32_t complete = (1U << kP671SpawnerTags.size()) - 1U;
    if (dimension != 0 || publishedMode != P671OrdinaryGroundNetworkIds::StateHashes ||
        root.empty() || root.size() > 512 || section[1] < -4 || section[1] > 19 ||
        nativeStorage.absoluteY() != section[1] || nativeStorage.layerCount() == 0) return false;

    PacketCursor cursor(root);
    if (cursor.byte() != 10 || !cursor.readString().empty()) return false;
    std::array<std::int32_t, 3> position{};
    std::array<std::int16_t, 7> timings{};
    std::string_view actor;
    std::uint32_t seen = 0;
    std::size_t versionStart = 0, versionEnd = 0;
    while (cursor.valid()) {
        const auto start = cursor.offset();
        const auto type = cursor.byte();
        if (type == 0) break;
        const auto name = cursor.readString();
        const auto match = std::find_if(kP671SpawnerTags.begin(), kP671SpawnerTags.end(),
            [name](const P671SpawnerTag& tag) { return tag.name == name; });
        if (match == kP671SpawnerTags.end() || match->type != type) return false;
        const auto field = static_cast<std::size_t>(match - kP671SpawnerTags.begin());
        const auto mask = 1U << field;
        if (seen & mask) return false;
        seen |= mask;
        switch (field) {
        case SpawnerVersion:
            if (cursor.signed32() != 0) return false;
            versionStart = start;
            versionEnd = cursor.offset();
            break;
        case SpawnerId:
            if (cursor.readString() != "MobSpawner") return false;
            break;
        case SpawnerX: case SpawnerY: case SpawnerZ:
            position[field - SpawnerX] = cursor.signed32();
            break;
        case SpawnerEntity:
            actor = cursor.readString();
            if (!IsP671OrdinarySpawnerActor(actor)) return false;
            break;
        case SpawnerWidth: case SpawnerHeight: case SpawnerScale: {
            const auto value = cursor.finiteFloat();
            if (!(value > 0.0F && value <= 16.0F)) return false;
            break;
        }
        default:
            timings[field - SpawnerDelay] = std::bit_cast<std::int16_t>(cursor.little16());
            break;
        }
    }
    if (seen != complete || !cursor.finished() || timings[0] < -1 || timings[1] < 0 ||
        timings[2] < timings[1] || timings[3] < 1 || timings[4] < 1 ||
        timings[5] < 1 || timings[6] < 0) return false;

    std::array<std::uint32_t, 3> local{};
    for (std::size_t axis = 0; axis < position.size(); ++axis) {
        if (FloorP671SpawnerToSection(position[axis]) != section[axis]) return false;
        local[axis] = static_cast<std::uint32_t>(position[axis]) & 15U;
    }
    const auto networkId = nativeStorage.blockNetworkId(0, (local[0] << 8U) | (local[2] << 4U) | local[1]);
    if (!networkId || ProjectP2225TerrainToP671(*networkId) != kMobSpawnerHash) return false;

    std::string projected(root.substr(0, versionStart));
    projected.append(root.substr(versionEnd));
    output.swap(projected);
    if (observed) *observed = {*networkId, actor};
    return true;
}

} // namespace magicstar::packet_adapters
