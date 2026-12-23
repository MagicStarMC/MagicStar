#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/P662Terrain.h"
#include "MagicStar/PacketAdapters/P120/P671BiomeDefinitions.h"
#include "MagicStar/PacketAdapters/P120/P671LevelChunk.h"
#include "MagicStar/PacketAdapters/P120/P671PostPackControl.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP662LevelChunkPacketId = 58;
inline constexpr std::uint32_t kP662BiomeDefinitionListPacketId = 122;
inline constexpr std::uint32_t kP662SubChunkPacketId = 174;
inline constexpr std::uint32_t kP662SubChunkRequestPacketId = 175;

// Both pinned PMMP BedrockData files (IDs and network NBT) and both exact
// BDS biome exports are pairwise byte-identical in 662 and 671. This is
// specifically shared vanilla data, not a cross-version block palette.
[[nodiscard]] inline std::string_view P662BiomeDefinitionBody() {
    return P671BiomeDefinitionBody();
}

namespace detail {

struct P662SubChunkTarget : P671SubChunkTarget {
    static std::optional<std::uint32_t> Project(std::uint32_t sourceId) {
        return ProjectP2225TerrainToP662(sourceId);
    }
};

} // namespace detail

// The pinned 662 LevelChunk has the same uncached shapes and biome storage
// rules as 671, but a strictly different set of proven block palette hashes.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225LevelChunkToP662(
    std::string_view body, std::string& output) {
    using Status = P2225ChunkConversionStatus;
    if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
    const auto source = detail::ReadP2225LevelChunk(body);
    if (!source) return Status::Malformed;
    if (source->cached || !source->hashes.empty() || source->biome_update) return Status::Unsupported;

    detail::ChunkCursor position(source->position);
    (void)position.Signed32();
    (void)position.Signed32();
    const auto dimension = position.Signed32();
    if (!position.Finished()) return Status::Malformed;
    if (dimension < 0 || static_cast<std::size_t>(dimension) >= detail::kP671ChunkBounds.size()) {
        return Status::Unsupported;
    }
    const auto bounds = detail::kP671ChunkBounds[static_cast<std::size_t>(dimension)];
    if (source->count > bounds.sectionCount ||
        (source->limit && (source->count != 0 ||
                          *source->limit > static_cast<std::int32_t>(bounds.sectionCount)))) {
        return Status::Unsupported;
    }
    auto tail = source->payload;
    std::string payload;
    payload.reserve(tail.size());
    for (std::uint32_t i = 0; i < source->count; ++i) {
        const auto subchunk = NetworkSubChunkView::readPrefix(tail);
        if (!subchunk || subchunk->absoluteY() != bounds.minimumSection + static_cast<std::int32_t>(i)) {
            return Status::Malformed;
        }
        bool allExact = true;
        const auto map = [&](std::uint32_t sourceId) {
            const auto target = ProjectP2225TerrainToP662(sourceId);
            allExact &= target.has_value();
            return target;
        };
        std::string rewritten;
        if (!subchunk->rewritePalettePrefix(map, rewritten) || !allExact) return Status::Unsupported;
        if (!detail::AppendChunkBytes(payload, rewritten)) return Status::TooLarge;
        tail.remove_prefix(subchunk->consumedBytes());
    }

    // Same named numeric IDs, dimension bounds, palette and border grammar.
    // Shared reader rejects unknown/malformed IDs, custom NBT and border data.
    const auto biomes = detail::WriteP671LevelChunkBiomes(tail, bounds.sectionCount, payload);
    if (biomes != Status::Converted) return biomes;
    std::string converted(source->position);
    if (source->limit == -1) {
        wire::appendVarUInt32(converted, 0xffffffffU);
    } else if (source->limit && *source->limit > 0) {
        wire::appendVarUInt32(converted, 0xfffffffeU);
        converted.push_back(static_cast<char>(*source->limit - 1)); // Highest occupied index, LE16.
        converted.push_back('\0');
    } else {
        wire::appendVarUInt32(converted, source->count); // Full inline / empty column.
    }
    converted.push_back('\0'); // Cache off.
    wire::appendVarUInt32(converted, static_cast<std::uint32_t>(payload.size()));
    if (!detail::AppendChunkBytes(converted, payload)) return Status::TooLarge;
    output.swap(converted);
    return Status::Converted;
}

// 662 and 671 both use a single bounded height map and old fixed LE32
// entry count. Unknown or unused palette slots are never repaired.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225SubChunkToP662(
    std::string_view body, std::string& output) {
    using Status = P2225ChunkConversionStatus;
    if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
    detail::ChunkCursor cursor(body);
    const auto header = detail::ReadP2225SubChunkHeader(cursor);
    if (!cursor.Valid()) return Status::Malformed;
    if (header.dimension < 0 || header.dimension > 2 || header.count > 1024) return Status::Unsupported;

    bool allExact = true;
    const auto map = [&](std::uint32_t id) {
        const auto target = ProjectP2225TerrainToP662(id);
        allExact &= target.has_value();
        return target;
    };
    std::string converted;
    const auto status = detail::ConvertSubChunk<detail::P662SubChunkTarget>(
        body, converted, nullptr, nullptr, map);
    if (status != Status::Converted) return status;
    if (!allExact) return Status::Unsupported;
    output.swap(converted);
    return Status::Converted;
}

// The two pinned clients use the same signed-coordinate, LE32-count frame.
// This only validates/reorders bytes; session ownership/radius are not granted.
[[nodiscard]] inline bool ProjectP662SubChunkRequestToP2225(std::string_view frame, std::string& output) {
    return ProjectP671SubChunkRequestToP2225(frame, output);
}

} // namespace magicstar::packet_adapters
