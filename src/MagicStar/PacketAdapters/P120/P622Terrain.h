#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P622TerrainData.h"
#include "MagicStar/PacketAdapters/P120/P671Terrain.h"

namespace magicstar::packet_adapters {

// The mode in the 622 StartGame actually sent to this connection. Neither
// mode falls back to the other, or to a later release's numbers.
enum class P622TerrainNetworkIds { PaletteOrdinals, StateHashes };

namespace detail {

[[nodiscard]] consteval std::uint64_t P622TerrainBaseFingerprint() {
    std::uint64_t fingerprint = 0xcbf29ce484222325ULL;
    for (const auto hash : kP671SharedP944StateHashes)
        fingerprint = (fingerprint ^ hash) * 0x100000001b3ULL;
    return fingerprint;
}

static_assert(kP622OrdinalsByPositiveHash.size() == kP671SharedP944StateHashes.size());
static_assert(P622TerrainBaseFingerprint() == kP622ReviewedTerrainBaseFingerprint);

} // namespace detail

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP622(
    std::uint32_t sourceId, P622TerrainNetworkIds publishedMode) {
    if (sourceId == 0 || sourceId == 0xfffffffeU) return std::nullopt;
    const auto key = ProjectP2225TerrainToP671(sourceId);
    if (!key) return std::nullopt;
    const auto& native = detail::kP671SharedP944StateHashes;
    const auto match = std::lower_bound(native.begin(), native.end(), *key);
    if (match == native.end() || *match != *key) return std::nullopt;
    auto ordinal = detail::kP622OrdinalsByPositiveHash[static_cast<std::size_t>(match - native.begin())];
    auto targetHash = *key;
    if (ordinal >= detail::kP622PaletteOrdinalCount) {
        // The only aliases are the independently proved stock stone,
        // planks and grass reversals. No general name fallback.
        const auto& migrations = detail::kP622ReviewedTerrainMigrations;
        const auto migration = std::lower_bound(migrations.begin(), migrations.end(), *key,
            [](const auto& row, auto hash) { return row.source_hash < hash; });
        if (migration == migrations.end() || migration->source_hash != *key) return std::nullopt;
        ordinal = migration->target_ordinal;
        targetHash = migration->target_hash;
    }
    if (ordinal >= detail::kP622PaletteOrdinalCount || ordinal == detail::kP622UnknownPaletteOrdinal)
        return std::nullopt;
    switch (publishedMode) {
    case P622TerrainNetworkIds::PaletteOrdinals: return ordinal; // Ordinal 0 is a real block.
    case P622TerrainNetworkIds::StateHashes: return targetHash; // Checked against 622 published IDs.
    }
    return std::nullopt;
}

// Ordinary #21 only. Packet #58 and synced/chunk updates require their own
// 622 layouts and coordinated verification with the same published mode.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP622(
    std::string_view body, std::string& output, P622TerrainNetworkIds publishedMode) {
    return detail::ConvertBlockUpdate<detail::SingleHeightMapChunkTarget>(21U, body, output,
        [publishedMode](std::uint32_t sourceId) { return ProjectP2225TerrainToP622(sourceId, publishedMode); });
}

} // namespace magicstar::packet_adapters
