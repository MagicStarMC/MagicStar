#pragma once

#include <optional>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225ChunkReader.h"

namespace magicstar::native {

// Observe a body only after the ordinary legacy converter validated and
// produced it. 649 and 662 retain dimension explicitly; do not read a
// 630 body with this parser. Null is unusable proof, not an inline column.
[[nodiscard]] inline std::optional<bool> P120ProjectedDimensionedColumnRequiresSubChunks(std::string_view body) {
    using namespace packet_adapters;
    if (body.size() > kP2225ChunkBodyBudget) return std::nullopt;
    packet_adapters::detail::ChunkCursor cursor(body);
    (void)cursor.Signed32();
    (void)cursor.Signed32();
    if (cursor.Signed32() != 0) return std::nullopt;
    const auto count = cursor.Var32();
    const bool requested = count == 0xffffffffU || count == 0xfffffffeU;
    if (!requested && count > 24) return std::nullopt;
    if (count == 0xfffffffeU) {
        const auto highest = cursor.Take(2);
        if (!cursor.Valid()) return std::nullopt;
        const auto index = static_cast<std::uint8_t>(highest[0]) |
            (static_cast<std::uint32_t>(static_cast<std::uint8_t>(highest[1])) << 8);
        if (index >= 24) return std::nullopt;
    }
    if (cursor.Byte() != 0) return std::nullopt; // Native converter only emits uncached columns.
    (void)cursor.Slice();
    if (!cursor.Finished()) return std::nullopt;
    return requested;
}

// A genuine response must have provided at least one complete or all-air
// Overworld section. A rejected/not-found reply is not terrain. This is
// the independently verified, uncached 589..649 #174 output envelope,
// with one map and a fixed LE32 count. No source positions are fabricated.
[[nodiscard]] inline bool P120ProjectedSubChunkProvidesTerrain(std::string_view body) {
    using namespace packet_adapters;
    if (body.size() > kP2225ChunkBodyBudget) return false;
    packet_adapters::detail::ChunkCursor cursor(body);
    if (cursor.Byte() != 0 || cursor.Signed32() != 0) return false;
    for (unsigned axis = 0; axis != 3; ++axis) (void)cursor.Signed32();
    const auto countBytes = cursor.Take(4);
    if (!cursor.Valid()) return false;
    const auto count = wire::little32(countBytes);
    if (count == 0 || count > 1024) return false;
    bool hasTerrain = false;
    for (std::uint32_t index = 0; index < count; ++index) {
        (void)cursor.Take(3); // Relative position.
        const auto result = cursor.Byte();
        const auto section = cursor.Slice();
        const auto map = cursor.Byte();
        if (!cursor.Valid() || result == 0 || result > 6 || map > 3) return false;
        if (map == 1) (void)cursor.Take(256);
        if ((result == 1) == section.empty()) return false;
        hasTerrain |= result == 1 || result == 6;
    }
    return cursor.Finished() && hasTerrain;
}

} // namespace magicstar::native
