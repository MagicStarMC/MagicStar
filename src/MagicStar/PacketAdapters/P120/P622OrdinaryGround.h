#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P622OrdinaryGroundData.h"
#include "MagicStar/PacketAdapters/P120/P622Terrain.h"
#include "MagicStar/PacketAdapters/P120/P671OrdinaryGround.h"

namespace magicstar::packet_adapters {

// Explicit 622 opt-in for the currently published mode. The ordinary
// terrain projection and same-generation runtime guards are unchanged.
[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP622WithOrdinaryGround(
    std::uint32_t sourceId, P622TerrainNetworkIds publishedMode) {
    if (publishedMode != P622TerrainNetworkIds::StateHashes &&
        publishedMode != P622TerrainNetworkIds::PaletteOrdinals) return std::nullopt;

    const auto& rows = detail::kP622OrdinaryGroundRows;
    const auto match = std::lower_bound(rows.begin(), rows.end(), sourceId,
        [](const auto& row, auto id) { return row.native_id < id; });
    if (match == rows.end() || match->native_id != sourceId)
        return ProjectP2225TerrainToP622(sourceId, publishedMode);

    // Reuse the verified native identity guard, not a newer family's ordinal.
    const auto source = ProjectP2225TerrainToP671WithOrdinaryGround(
        sourceId, P671OrdinaryGroundNetworkIds::StateHashes);
    if (!source || *source != match->target_hash) return std::nullopt;
    if (publishedMode == P622TerrainNetworkIds::StateHashes) return match->target_hash;
    return match->ordinal;
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP622WithOrdinaryGround(
    std::string_view body, std::string& output, P622TerrainNetworkIds publishedMode) {
    if (publishedMode != P622TerrainNetworkIds::StateHashes &&
        publishedMode != P622TerrainNetworkIds::PaletteOrdinals) return P2225ChunkConversionStatus::Unsupported;
    return detail::ConvertBlockUpdate<detail::SingleHeightMapChunkTarget>(21U, body, output,
        [publishedMode](std::uint32_t sourceId) {
            return ProjectP2225TerrainToP622WithOrdinaryGround(sourceId, publishedMode);
        });
}

} // namespace magicstar::packet_adapters
