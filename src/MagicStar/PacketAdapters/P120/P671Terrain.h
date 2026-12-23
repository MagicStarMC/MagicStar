#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P671TerrainData.h"
#include "MagicStar/PacketAdapters/P944/P944ChunkDelivery.h"

namespace magicstar::packet_adapters {

// Compose only the canonical, unchanged portion of the already-pinned native
// 2225 -> 944 block projection with the typed 944 -> 671 intersection. Neither
// the 944 display alias policy nor the 685 palette is a 671 fallback.
[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP671(std::uint32_t sourceId) {
    const auto* row = FindBlockProjectionRow(detail::kP944BlockProjectionRows, sourceId);
    if (!row || row->target != row->sourceHash ||
        !std::binary_search(detail::kP671SharedP944StateHashes.begin(), detail::kP671SharedP944StateHashes.end(),
                            row->sourceHash)) {
        return std::nullopt;
    }
    return row->sourceHash;
}

namespace detail {

struct P671SubChunkTarget : SingleHeightMapChunkTarget {
    static std::optional<std::uint32_t> Project(std::uint32_t sourceId) {
        return ProjectP2225TerrainToP671(sourceId);
    }

    static std::uint32_t RejectionReasons(const P2225SubChunkEntryView& view,
                                          const NetworkSubChunkView* storage) {
        auto reasons = SingleHeightMapChunkTarget::RejectionReasons(view);
        if (view.result > 6 || view.maps.front().type > 3) reasons |= 2U;
        const auto payload = view.payload.value_or(std::string_view{});
        if (view.result == 1) {
            // The trailing block-entity grammar is a separate versioned path.
            if (!storage || storage->consumedBytes() != payload.size()) reasons |= 4U;
        } else if (!payload.empty()) {
            reasons |= 4U;
        }
        return reasons;
    }
};

template <class Target, class Project>
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP671SubChunkWithProjection(
    std::string_view body, std::string& output, const Project& projectBlock) {
    using Status = P2225ChunkConversionStatus;
    bool unmappedSlot = false;
    const auto project = [&unmappedSlot, &projectBlock](std::uint32_t sourceId) {
        auto target = projectBlock(sourceId);
        unmappedSlot |= !target.has_value();
        return target;
    };
    std::string converted;
    const auto status = ConvertSubChunk<Target>(body, converted, nullptr, nullptr, project);
    if (status != Status::Converted) return status;
    // Unlike the generic projection policy, 671 does not replace even unused slots.
    if (unmappedSlot) return Status::Unsupported;
    output.swap(converted);
    return Status::Converted;
}

} // namespace detail

// 671 uses an uncached envelope with one height map. The default identity
// projection is unchanged; a reviewed lab profile selects its map explicitly.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225SubChunkToP671(
    std::string_view body, std::string& output) {
    return detail::ConvertP671SubChunkWithProjection<detail::P671SubChunkTarget>(
        body, output, ProjectP2225TerrainToP671);
}

// BlockUpdate's ordinary block-position layout is present in the 671 codec.
// Leave synced and batched block updates for a separate review.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP671(
    std::string_view body, std::string& output) {
    return detail::ConvertBlockUpdate<detail::P671SubChunkTarget>(21U, body, output);
}

} // namespace magicstar::packet_adapters
