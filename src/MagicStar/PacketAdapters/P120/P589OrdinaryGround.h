#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P589OrdinaryGroundData.h"
#include "MagicStar/PacketAdapters/P120/P589Terrain.h"
#include "MagicStar/PacketAdapters/P120/P671OrdinaryGround.h"

namespace magicstar::packet_adapters {

// Explicit 589 opt-in for the currently published mode. The ordinary
// terrain projection and same-generation runtime guards are unchanged.
[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP589WithOrdinaryGround(
    std::uint32_t sourceId, P589TerrainNetworkIds publishedMode) {
    if (publishedMode != P589TerrainNetworkIds::StateHashes &&
        publishedMode != P589TerrainNetworkIds::PaletteOrdinals) return std::nullopt;

    const auto& rows = detail::kP589OrdinaryGroundRows;
    const auto match = std::lower_bound(rows.begin(), rows.end(), sourceId,
        [](const auto& row, auto id) { return row.native_id < id; });
    if (match == rows.end() || match->native_id != sourceId)
        return ProjectP2225TerrainToP589(sourceId, publishedMode);

    // Reuse the verified native identity guard, not a newer family's ordinal.
    const auto source = ProjectP2225TerrainToP671WithOrdinaryGround(
        sourceId, P671OrdinaryGroundNetworkIds::StateHashes);
    if (!source || *source != match->target_hash) return std::nullopt;
    if (publishedMode == P589TerrainNetworkIds::StateHashes) return match->target_hash;
    return match->ordinal;
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP589WithOrdinaryGround(
    std::string_view body, std::string& output, P589TerrainNetworkIds publishedMode) {
    if (publishedMode != P589TerrainNetworkIds::StateHashes &&
        publishedMode != P589TerrainNetworkIds::PaletteOrdinals) return P2225ChunkConversionStatus::Unsupported;
    return detail::ConvertBlockUpdate<detail::SingleHeightMapChunkTarget>(21U, body, output,
        [publishedMode](std::uint32_t sourceId) {
            return ProjectP2225TerrainToP589WithOrdinaryGround(sourceId, publishedMode);
        });
}

} // namespace magicstar::packet_adapters
