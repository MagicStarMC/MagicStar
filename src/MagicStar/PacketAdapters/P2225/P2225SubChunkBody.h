#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225ChunkReader.h"

#include <span>

namespace magicstar::packet_adapters::detail {

struct P2225SubChunkStorage {
    std::array<std::int8_t, 3> offsets;
    std::string_view terrain;
    struct HeightMap {
        std::uint8_t type;
        std::string_view rows;
    };
    std::array<HeightMap, 2> maps;
};

inline constexpr std::size_t kSubChunkLookupEntries = 64;

// A lookup key for the non-cached, all-success source envelope. Only the
// existing reader/converter can validate it for cache admission.
[[nodiscard]] inline bool WriteP2225SubChunkLookupBody(
    std::int32_t dimension, const std::array<std::int32_t, 3>& center,
    std::span<const P2225SubChunkStorage> entries, std::string& body
) {
    if (entries.empty() || entries.size() > kSubChunkLookupEntries) return false;
    constexpr std::size_t heightMapSize = 16 * 16;
    std::size_t capacity = 1 + 5 + 12 + 5;
    for (const auto& entry : entries) {
        capacity += 3 + 2 + 5 + 2 * 2 + 1;
        for (const auto& map : entry.maps) {
            if (map.type > 4 || (map.type == 1 ? map.rows.size() != heightMapSize : !map.rows.empty())) {
                return false;
            }
            if (!map.rows.empty()) capacity += heightMapSize + 16;
        }
        if (entry.terrain.empty() || capacity > kP2225ChunkBodyBudget ||
            entry.terrain.size() > kP2225ChunkBodyBudget - capacity) {
            return false;
        }
        capacity += entry.terrain.size();
    }

    body.reserve(capacity);
    body.clear();
    body.push_back('\0'); // No client-blob-cache delivery.
    AppendChunkSigned(body, dimension);
    for (auto axis : center) AppendChunkFixed32(body, std::bit_cast<std::uint32_t>(axis));
    wire::appendVarUInt32(body, static_cast<std::uint32_t>(entries.size()));
    for (const auto& entry : entries) {
        for (auto offset : entry.offsets) body.push_back(static_cast<char>(offset));
        body.append("\1\1", 2); // Success, with terrain data.
        wire::appendVarUInt32(body, static_cast<std::uint32_t>(entry.terrain.size()));
        body.append(entry.terrain);
        for (const auto& map : entry.maps) {
            body.push_back(static_cast<char>(map.type));
            body.push_back(static_cast<char>(!map.rows.empty()));
            for (std::size_t offset = 0; offset < map.rows.size(); offset += 16) {
                body.push_back('\x10');
                body.append(map.rows.data() + offset, 16);
            }
        }
        body.push_back('\0');
    }
    return true;
}

} // namespace magicstar::packet_adapters::detail
