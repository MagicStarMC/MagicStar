#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P662TerrainData.h"
#include "MagicStar/PacketAdapters/P120/P671Terrain.h"

namespace magicstar::packet_adapters {
namespace detail {

// If the exact 671 positive allowlist is changed, the 662 exclusion proof
// must be regenerated. This is a snapshot guard, not a security hash.
[[nodiscard]] consteval std::uint64_t P662TerrainParentFingerprint() {
    std::uint64_t fingerprint = 0xcbf29ce484222325ULL;
    for (const auto hash : kP671SharedP944StateHashes) {
        fingerprint = (fingerprint ^ hash) * 0x100000001b3ULL;
    }
    return fingerprint;
}

static_assert(P662TerrainParentFingerprint() == kP662ReviewedParentTerrainFingerprint);
static_assert(kP671SharedP944StateHashes.size() ==
              kP662ExactNativeTerrainCount + kP662ExcludedP671TerrainHashes.size());

[[nodiscard]] constexpr bool P662ExcludedTerrainHash(std::uint32_t hash) {
    return hash == 0 || hash == 0xfffffffeU ||
           std::binary_search(kP662ExcludedP671TerrainHashes.begin(), kP662ExcludedP671TerrainHashes.end(), hash);
}

} // namespace detail

// This is the allowlist shared with the pinned native profile, not every
// block state that is defined by 662. Zero and the unknown placeholder are
// excluded independently of any inherited data.
[[nodiscard]] constexpr bool IsP662ExactTargetTerrainHash(std::uint32_t hash) {
    return !detail::P662ExcludedTerrainHash(hash) &&
           std::binary_search(detail::kP671SharedP944StateHashes.begin(), detail::kP671SharedP944StateHashes.end(), hash);
}

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP662(std::uint32_t sourceId) {
    if (sourceId == 0 || sourceId == 0xfffffffeU) return std::nullopt;
    const auto hash = ProjectP2225TerrainToP671(sourceId);
    if (!hash || detail::P662ExcludedTerrainHash(*hash)) return std::nullopt;
    return hash;
}

namespace detail {

struct P662SingleBlockTarget : SingleHeightMapChunkTarget {
    static std::optional<std::uint32_t> Project(std::uint32_t sourceId) {
        return ProjectP2225TerrainToP662(sourceId);
    }
};

} // namespace detail

// #21 only. The pinned 662 and 671 schemas both use the old unsigned Y
// representation and the same three unsigned fields after block position.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP662(
    std::string_view body, std::string& output) {
    return detail::ConvertBlockUpdate<detail::P662SingleBlockTarget>(21U, body, output);
}

} // namespace magicstar::packet_adapters
