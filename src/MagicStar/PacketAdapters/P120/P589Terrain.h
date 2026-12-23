#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P589TerrainData.h"
#include "MagicStar/PacketAdapters/P120/P618Terrain.h"

namespace magicstar::packet_adapters {

// Use the block ID format actually sent to the same 589 client in StartGame.
enum class P589TerrainNetworkIds { PaletteOrdinals, StateHashes };

namespace detail {

[[nodiscard]] consteval std::uint64_t P589P618TerrainFingerprint() {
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

static_assert(P589P618TerrainFingerprint() == kP589ReviewedP618TerrainFingerprint,
              "Revalidate the 589 terrain delta after changing the pinned 618 projection");
static_assert(std::is_sorted(kP589BlockedP618Hashes.begin(), kP589BlockedP618Hashes.end()));

} // namespace detail

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP589(
    std::uint32_t sourceId, P589TerrainNetworkIds publishedMode) {
    switch (publishedMode) {
    case P589TerrainNetworkIds::StateHashes: {
        const auto hash = ProjectP2225TerrainToP618(sourceId, P618TerrainNetworkIds::StateHashes);
        const auto& rejected = detail::kP589BlockedP618Hashes;
        if (!hash || *hash == 0 || *hash == 0xfffffffeU ||
            std::binary_search(rejected.begin(), rejected.end(), *hash))
            return std::nullopt;
        return hash;
    }
    case P589TerrainNetworkIds::PaletteOrdinals: {
        const auto parent = ProjectP2225TerrainToP618(sourceId, P618TerrainNetworkIds::PaletteOrdinals);
        if (!parent) return std::nullopt;
        const auto& ranges = detail::kP589TerrainOrdinalRanges;
        const auto match = std::lower_bound(ranges.begin(), ranges.end(), *parent,
            [](const auto& range, auto ordinal) { return range.last_618 < ordinal; });
        if (match == ranges.end() || *parent < match->first_618) return std::nullopt;
        const auto ordinal = static_cast<std::int32_t>(*parent) + match->adjustment;
        if (ordinal < 0 || static_cast<std::uint32_t>(ordinal) >= detail::kP589TerrainOrdinalCount ||
            ordinal == detail::kP589UnknownTerrainOrdinal)
            return std::nullopt;
        return static_cast<std::uint32_t>(ordinal);
    }
    }
    return std::nullopt;
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP589(
    std::string_view body, std::string& output, P589TerrainNetworkIds publishedMode) {
    return detail::ConvertBlockUpdate<detail::SingleHeightMapChunkTarget>(21U, body, output,
        [publishedMode](std::uint32_t sourceId) { return ProjectP2225TerrainToP589(sourceId, publishedMode); });
}

} // namespace magicstar::packet_adapters
