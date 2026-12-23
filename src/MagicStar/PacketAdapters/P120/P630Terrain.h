#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P630TerrainData.h"
#include "MagicStar/PacketAdapters/P120/P671Terrain.h"

namespace magicstar::packet_adapters {

// The mode in the 630 StartGame actually sent to this connection. Neither
// mode falls back to the other, or to a later release's numbers.
enum class P630TerrainNetworkIds { PaletteOrdinals, StateHashes };

namespace detail {

[[nodiscard]] consteval std::uint64_t P630TerrainBaseFingerprint() {
    std::uint64_t fingerprint = 0xcbf29ce484222325ULL;
    for (const auto hash : kP671SharedP944StateHashes)
        fingerprint = (fingerprint ^ hash) * 0x100000001b3ULL;
    return fingerprint;
}

static_assert(kP630OrdinalsByPositiveHash.size() == kP671SharedP944StateHashes.size());
static_assert(P630TerrainBaseFingerprint() == kP630ReviewedTerrainBaseFingerprint);

} // namespace detail

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP630(
    std::uint32_t sourceId, P630TerrainNetworkIds publishedMode) {
    if (sourceId == 0 || sourceId == 0xfffffffeU) return std::nullopt;
    const auto key = ProjectP2225TerrainToP671(sourceId);
    if (!key) return std::nullopt;
    const auto& native = detail::kP671SharedP944StateHashes;
    const auto match = std::lower_bound(native.begin(), native.end(), *key);
    if (match == native.end() || *match != *key) return std::nullopt;
    const auto ordinal = detail::kP630OrdinalsByPositiveHash[static_cast<std::size_t>(match - native.begin())];
    if (ordinal >= detail::kP630PaletteOrdinalCount || ordinal == detail::kP630UnknownPaletteOrdinal)
        return std::nullopt;
    switch (publishedMode) {
    case P630TerrainNetworkIds::PaletteOrdinals: return ordinal; // Ordinal 0 is a real block.
    case P630TerrainNetworkIds::StateHashes: return key; // Exactly checked against 630 published IDs.
    }
    return std::nullopt;
}

// Ordinary #21 only. Packet #58 and synced/chunk updates require their own
// 630 layouts and coordinated verification with the same published mode.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP630(
    std::string_view body, std::string& output, P630TerrainNetworkIds publishedMode) {
    return detail::ConvertBlockUpdate<detail::SingleHeightMapChunkTarget>(21U, body, output,
        [publishedMode](std::uint32_t sourceId) { return ProjectP2225TerrainToP630(sourceId, publishedMode); });
}

} // namespace magicstar::packet_adapters
