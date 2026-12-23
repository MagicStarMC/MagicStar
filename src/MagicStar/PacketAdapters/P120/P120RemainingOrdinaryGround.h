#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P120RemainingOrdinaryGroundData.h"
#include "MagicStar/PacketAdapters/P120/P671OrdinaryGround.h"

namespace magicstar::packet_adapters::detail {

template <const std::array<P120RemainingOrdinaryGroundRow, 4>& Rows, bool Ordinals, bool Hashes>
struct P120RemainingOrdinaryGroundAdapter {
    template <class Mode>
    [[nodiscard]] static constexpr bool Supports(Mode mode) {
        return (Ordinals && mode == Mode::PaletteOrdinals) || (Hashes && mode == Mode::StateHashes);
    }

    template <class Mode, class ProjectStrict>
    [[nodiscard]] static std::optional<std::uint32_t> Project(
        std::uint32_t sourceId, Mode mode, ProjectStrict strict) {
        if (!Supports(mode)) return std::nullopt;
        const auto match = std::lower_bound(Rows.begin(), Rows.end(), sourceId,
            [](const auto& row, auto id) { return row.native_id < id; });
        if (match == Rows.end() || match->native_id != sourceId) return strict(sourceId, mode);

        // Check the exact native hashed identity and reviewed legacy state.
        // A published ordinal always comes from this target's own palette.
        const auto legacy = ProjectP2225TerrainToP671WithOrdinaryGround(
            sourceId, P671OrdinaryGroundNetworkIds::StateHashes);
        if (!legacy || *legacy != match->target_hash) return std::nullopt;
        if (mode == Mode::PaletteOrdinals) return match->ordinal;
        return match->target_hash;
    }

    template <class Mode, class ProjectStrict>
    [[nodiscard]] static P2225ChunkConversionStatus Convert(
        std::string_view body, std::string& output, Mode mode, ProjectStrict strict) {
        if (!Supports(mode)) return P2225ChunkConversionStatus::Unsupported;
        return ConvertBlockUpdate<SingleHeightMapChunkTarget>(21U, body, output,
            [mode, strict](std::uint32_t sourceId) { return Project(sourceId, mode, strict); });
    }
};

} // namespace magicstar::packet_adapters::detail
