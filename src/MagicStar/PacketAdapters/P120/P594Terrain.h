#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P594TerrainData.h"
#include "MagicStar/PacketAdapters/P120/P618Terrain.h"

namespace magicstar::packet_adapters {

// Only the ordinary palette ordinals are verified for these 594 snapshots.
enum class P594TerrainNetworkIds { PaletteOrdinals, StateHashes };

namespace detail {

[[nodiscard]] consteval std::uint64_t P594ReviewedP618TerrainFingerprint() {
    std::uint64_t result = 0xcbf29ce484222325ULL;
    const auto add = [&result](std::uint64_t value) {
        result = (result ^ value) * 0x100000001b3ULL;
    };
    add(kP618P622TerrainBaseFingerprint);
    add(kP618TerrainOrdinalCount);
    add(kP618UnknownTerrainOrdinal);
    add(kP618TerrainOrdinalRanges.size());
    for (const auto& range : kP618TerrainOrdinalRanges) {
        add(range.first_622);
        add(range.last_622);
        add(range.adjustment);
    }
    add(kP618BlockedP622Hashes.size());
    for (const auto hash : kP618BlockedP622Hashes) add(hash);
    return result;
}

static_assert(P594ReviewedP618TerrainFingerprint() == kP594ReviewedP618TerrainFingerprint,
              "Revalidate the 594 ordinal delta after changing the pinned 618 projection");

} // namespace detail

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP594(
    std::uint32_t sourceId, P594TerrainNetworkIds publishedMode) {
    if (publishedMode != P594TerrainNetworkIds::PaletteOrdinals) return std::nullopt;
    const auto parent = ProjectP2225TerrainToP618(sourceId, P618TerrainNetworkIds::PaletteOrdinals);
    if (!parent) return std::nullopt;

    const auto& ranges = detail::kP594TerrainOrdinalRanges;
    const auto match = std::lower_bound(ranges.begin(), ranges.end(), *parent,
        [](const auto& range, auto ordinal) { return range.last_618 < ordinal; });
    if (match == ranges.end() || *parent < match->first_618) return std::nullopt;
    const auto ordinal = static_cast<std::int32_t>(*parent) + match->adjustment;
    if (ordinal < 0 || static_cast<std::uint32_t>(ordinal) >= detail::kP594TerrainOrdinalCount ||
        ordinal == detail::kP594UnknownTerrainOrdinal)
        return std::nullopt;
    return static_cast<std::uint32_t>(ordinal);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP594(
    std::string_view body, std::string& output, P594TerrainNetworkIds publishedMode) {
    if (publishedMode != P594TerrainNetworkIds::PaletteOrdinals) return P2225ChunkConversionStatus::Unsupported;
    return detail::ConvertBlockUpdate<detail::SingleHeightMapChunkTarget>(21U, body, output,
        [publishedMode](std::uint32_t sourceId) { return ProjectP2225TerrainToP594(sourceId, publishedMode); });
}

} // namespace magicstar::packet_adapters
