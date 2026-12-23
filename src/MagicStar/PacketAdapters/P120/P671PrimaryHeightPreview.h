#pragma once

#include <bit>
#include <cstdint>

#include "MagicStar/PacketAdapters/P120/P671GroundDelivery.h"

namespace magicstar::packet_adapters::detail {

// Mojang's old single map: [z][x] 16x16 cells, signed -1..16.
[[nodiscard]] inline bool P671HasCanonicalHeightRows(const P2225HeightMapView& map) {
    if (map.type != 1 || !map.rows) return false;
    for (const auto row : *map.rows) {
        if (row.size() != 16) return false;
        for (const char octet : row) {
            const auto height = std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(octet));
            if (height < -1 || height > 16) return false;
        }
    }
    return true;
}

// This certifies the modern AllCopied marker shape, not what a renderer copies.
[[nodiscard]] inline bool P671IsReviewedPrimaryAndRenderCopyMarker(const P2225SubChunkEntryView& entry) {
    const auto& render = entry.maps[1];
    return entry.result == 1 && entry.payload && !entry.blob && render.type == 4 && !render.rows &&
           P671HasCanonicalHeightRows(entry.maps[0]);
}

// Deliberately no ProjectReviewedTail: same-packet combinations with any
// block-entity suffix are not this experiment. The original sender still
// attempts its independent strict, reviewed spawner path first.
struct P671RetainedPrimaryHeightTarget : P671SubChunkTarget {
    static std::uint32_t RejectionReasons(const P2225SubChunkEntryView& entry,
                                          const NetworkSubChunkView* storage) {
        if (!P671IsReviewedPrimaryAndRenderCopyMarker(entry))
            return P671GroundSubChunkTarget::RejectionReasons(entry, storage);
        // Adjust only the proof view passed to the existing validator.
        // The writer already accepts ONLY the original primary map, and
        // gets the untouched source entry. No copied render map is built.
        auto primaryOnlyProof = entry;
        primaryOnlyProof.maps[1] = {};
        return P671GroundSubChunkTarget::RejectionReasons(primaryOnlyProof, storage);
    }
};

} // namespace magicstar::packet_adapters::detail
