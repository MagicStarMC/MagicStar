#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P618TerrainData.h"
#include "MagicStar/PacketAdapters/P120/P622Terrain.h"

namespace magicstar::packet_adapters {

// Always select the format advertised to the same 618 client in StartGame.
enum class P618TerrainNetworkIds { PaletteOrdinals, StateHashes };

namespace detail {

[[nodiscard]] consteval std::uint64_t P618ReviewedP622TerrainFingerprint() {
    std::uint64_t fingerprint = 0xcbf29ce484222325ULL;
    const auto add = [&fingerprint](std::uint64_t value) {
        fingerprint = (fingerprint ^ value) * 0x100000001b3ULL;
    };
    add(kP622PaletteOrdinalCount);
    add(kP622UnknownPaletteOrdinal);
    add(kP622OrdinalsByPositiveHash.size());
    for (const auto ordinal : kP622OrdinalsByPositiveHash) add(ordinal);
    add(kP622ReviewedTerrainMigrations.size());
    for (const auto& migration : kP622ReviewedTerrainMigrations) {
        add(migration.source_hash);
        add(migration.target_hash);
        add(migration.target_ordinal);
    }
    return fingerprint;
}

static_assert(P618ReviewedP622TerrainFingerprint() == kP618P622TerrainBaseFingerprint,
              "Revalidate the 618 delta after editing the shared 622 projection");
static_assert(std::is_sorted(kP618BlockedP622Hashes.begin(), kP618BlockedP622Hashes.end()));

} // namespace detail

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP618(
    std::uint32_t sourceId, P618TerrainNetworkIds publishedMode) {
    switch (publishedMode) {
    case P618TerrainNetworkIds::StateHashes: {
        const auto hash = ProjectP2225TerrainToP622(sourceId, P622TerrainNetworkIds::StateHashes);
        const auto& excluded = detail::kP618BlockedP622Hashes;
        // Four facing-property groups are not reversible by exact typed state.
        if (!hash || *hash == 0 || *hash == 0xfffffffeU ||
            std::binary_search(excluded.begin(), excluded.end(), *hash))
            return std::nullopt;
        return hash;
    }
    case P618TerrainNetworkIds::PaletteOrdinals: {
        const auto old = ProjectP2225TerrainToP622(sourceId, P622TerrainNetworkIds::PaletteOrdinals);
        if (!old) return std::nullopt;
        for (const auto& range : detail::kP618TerrainOrdinalRanges) {
            if (*old < range.first_622) return std::nullopt; // A 622-only facing state.
            if (*old <= range.last_622) {
                const auto target = *old + range.adjustment;
                if (target < detail::kP618TerrainOrdinalCount && target != detail::kP618UnknownTerrainOrdinal)
                    return target; // Zero is a legitimate palette ordinal.
                return std::nullopt;
            }
        }
        return std::nullopt;
    }
    }
    return std::nullopt;
}

// Ordinary #21 with old unsigned Y. LevelChunk/batched updates have separate
// envelope rules and must share this connection's real published ID mode.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP618(
    std::string_view body, std::string& output, P618TerrainNetworkIds publishedMode) {
    return detail::ConvertBlockUpdate<detail::SingleHeightMapChunkTarget>(21U, body, output,
        [publishedMode](std::uint32_t sourceId) { return ProjectP2225TerrainToP618(sourceId, publishedMode); });
}

} // namespace magicstar::packet_adapters
