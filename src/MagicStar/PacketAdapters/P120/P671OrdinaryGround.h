#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P671OrdinaryGroundData.h"
#include "MagicStar/PacketAdapters/P120/P671Terrain.h"

namespace magicstar::packet_adapters {

// Only the existing 671 hash-mode terrain path is covered here.
enum class P671OrdinaryGroundNetworkIds { PaletteOrdinals, StateHashes };

// Opt-in egress projection for the actual native hashed registry and the
// same connection's actual 671 StartGame mode. This does not change the
// shared identical-state set, item metadata, or incoming block mutations.
[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP671WithOrdinaryGround(
    std::uint32_t sourceId, P671OrdinaryGroundNetworkIds publishedMode) {
    if (publishedMode != P671OrdinaryGroundNetworkIds::StateHashes) return std::nullopt;

    const auto& rows = detail::kP671OrdinaryGroundRows;
    const auto match = std::lower_bound(rows.begin(), rows.end(), sourceId,
        [](const auto& row, auto id) { return row.native_id < id; });
    if (match == rows.end() || match->native_id != sourceId)
        return ProjectP2225TerrainToP671(sourceId);

    const auto* native = FindBlockProjectionRow(detail::kP944BlockProjectionRows, sourceId);
    if (!native || native->sourceHash != match->native_id || native->target != match->native_id)
        return std::nullopt; // Refuse a registry change rather than choosing a display alias.
    return match->target_hash;
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP671WithOrdinaryGround(
    std::string_view body, std::string& output, P671OrdinaryGroundNetworkIds publishedMode) {
    if (publishedMode != P671OrdinaryGroundNetworkIds::StateHashes)
        return P2225ChunkConversionStatus::Unsupported;
    return detail::ConvertBlockUpdate<detail::SingleHeightMapChunkTarget>(21U, body, output,
        [publishedMode](std::uint32_t sourceId) {
            return ProjectP2225TerrainToP671WithOrdinaryGround(sourceId, publishedMode);
        });
}

} // namespace magicstar::packet_adapters
