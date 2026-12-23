#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P649TerrainData.h"
#include "MagicStar/PacketAdapters/P120/P671Terrain.h"

namespace magicstar::packet_adapters {

// Must describe the #11 actually sent to this connection, not the native
// server setting. This adapter only has proven target ordinals.
enum class P649TerrainNetworkIds { PaletteOrdinals, StateHashes };

namespace detail {

[[nodiscard]] consteval std::uint64_t P649TerrainBaseFingerprint() {
    std::uint64_t fingerprint = 0xcbf29ce484222325ULL;
    for (const auto hash : kP671SharedP944StateHashes)
        fingerprint = (fingerprint ^ hash) * 0x100000001b3ULL;
    return fingerprint;
}

static_assert(kP649OrdinalsByPositiveHash.size() == kP671SharedP944StateHashes.size());
static_assert(P649TerrainBaseFingerprint() == kP649ReviewedTerrainBaseFingerprint);

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP649Ordinal(std::uint32_t sourceId) {
    if (sourceId == 0 || sourceId == 0xfffffffeU) return std::nullopt;
    const auto key = ProjectP2225TerrainToP671(sourceId);
    if (!key) return std::nullopt;
    const auto& positive = kP671SharedP944StateHashes;
    const auto match = std::lower_bound(positive.begin(), positive.end(), *key);
    if (match == positive.end() || *match != *key) return std::nullopt;
    const auto value = kP649OrdinalsByPositiveHash[static_cast<std::size_t>(match - positive.begin())];
    if (value >= kP649PaletteOrdinalCount || value == kP649UnknownPaletteOrdinal) return std::nullopt;
    return value; // 0 is an actual 649 block, distinct from nullopt.
}

struct P649OrdinalBlockUpdateTarget : SingleHeightMapChunkTarget {
    static std::optional<std::uint32_t> Project(std::uint32_t sourceId) {
        return ProjectP649Ordinal(sourceId);
    }
};

} // namespace detail

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP649(
    std::uint32_t sourceId, P649TerrainNetworkIds publishedMode) {
    if (publishedMode != P649TerrainNetworkIds::PaletteOrdinals) return std::nullopt;
    return detail::ProjectP649Ordinal(sourceId);
}

// #21 ordinary update, only for the explicit published ordinal mode. Does
// not implement chunks, synced updates, a profile switch, or native routing.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP649(
    std::string_view body, std::string& output, P649TerrainNetworkIds publishedMode) {
    if (publishedMode != P649TerrainNetworkIds::PaletteOrdinals) return P2225ChunkConversionStatus::Unsupported;
    return detail::ConvertBlockUpdate<detail::P649OrdinalBlockUpdateTarget>(21U, body, output);
}

} // namespace magicstar::packet_adapters
