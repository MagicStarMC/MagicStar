#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P120/P671Terrain.h"

namespace magicstar::packet_adapters {
namespace detail {

// Intersection by exact identifier and ID: PMMP BedrockData d7d709f
// biome_id_map.json (1.20.80, sha256 d2c30d83...fd0) and Helix's BDS
// 1.26.60.6 runtime data 8dbf6f6 data/files/bds/biome_ids.json
// (sha256 10d4e919...84bd). All 86 671 rows agree; 193-195 do not exist in 671.
inline constexpr std::array<std::uint16_t, 86> kP671SharedBiomeIds{
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19,
    20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37,
    38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 129, 130, 131, 132, 133,
    134, 140, 149, 151, 155, 156, 157, 158, 160, 161, 162, 163, 164, 165,
    166, 167, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189,
    190, 191, 192,
};

struct P671ChunkBounds {
    std::int32_t minimumSection;
    std::uint32_t sectionCount;
};

// PMMP 5.15.0 ChunkSerializer and Dragonfly 0.11.6 world/dimension.go
// agree on standard Overworld, Nether, and End bounds.
inline constexpr std::array kP671ChunkBounds{
    P671ChunkBounds{-4, 24}, P671ChunkBounds{0, 8}, P671ChunkBounds{0, 16},
};

// PMMP 5.15.0 ChunkSerializer plus Dragonfly's historical and p2225 chunk
// codecs: network storages have 4096 indices in LE words, signed varint
// palette size (except singleton) and IDs, and 0xff repeats the prior layer.
[[nodiscard]] inline P2225ChunkConversionStatus WriteP671LevelChunkBiomes(
    std::string_view input, std::uint32_t sections, std::string& output) {
    using Status = P2225ChunkConversionStatus;
    ChunkCursor cursor(input);
    constexpr std::uint32_t slots = 4096;
    for (std::uint32_t section = 0; section < sections; ++section) {
        const auto header = cursor.Byte();
        if (!cursor.Valid()) return Status::Malformed;
        if (header == 0xff) {
            if (section == 0) return Status::Malformed;
            output.push_back(static_cast<char>(0xff));
            continue;
        }
        if ((header & 1U) == 0) return Status::Unsupported;
        const auto bits = static_cast<unsigned>(header >> 1U);
        if (bits > 6 && bits != 8 && bits != 16) return Status::Malformed;
        std::string_view words;
        std::uint32_t paletteSize = 1;
        if (bits != 0) {
            const auto perWord = 32U / bits;
            words = cursor.Take(((slots + perWord - 1U) / perWord) * 4U);
            const auto count = cursor.Signed32();
            if (!cursor.Valid() || count < 1 || static_cast<std::uint32_t>(count) > std::min(slots, 1U << bits))
                return Status::Malformed;
            paletteSize = static_cast<std::uint32_t>(count);
            if (paletteSize != (1U << bits)) {
                const auto mask = (1U << bits) - 1U;
                auto remaining = slots;
                for (std::size_t offset = 0; offset < words.size(); offset += 4U) {
                    auto word = wire::little32(words.substr(offset, 4));
                    auto entries = std::min(perWord, remaining);
                    remaining -= entries;
                    for (; word != 0 && entries != 0; word >>= bits, --entries)
                        if ((word & mask) >= paletteSize) return Status::Malformed;
                }
            }
        }
        if (paletteSize > cursor.Remaining()) return Status::Malformed;
        output.push_back(static_cast<char>(header));
        if (!AppendChunkBytes(output, words)) return Status::TooLarge;
        if (bits != 0) AppendChunkSigned(output, static_cast<std::int32_t>(paletteSize));
        for (std::uint32_t slot = 0; slot < paletteSize; ++slot) {
            const auto id = cursor.Signed32();
            if (!cursor.Valid()) return Status::Malformed;
            if (id < 0 || !std::binary_search(kP671SharedBiomeIds.begin(), kP671SharedBiomeIds.end(), id))
                return Status::Unsupported;
            AppendChunkSigned(output, id);
        }
        if (output.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
    }
    // No border entries, block-entity NBT, or uninterpreted trailing bytes
    // in this lab route. Neither form can accidentally pass a modern tail.
    if (cursor.Remaining() == 0) return Status::Malformed;
    if (cursor.Byte() != 0 || !cursor.Finished()) return Status::Unsupported;
    output.push_back('\0');
    return output.size() <= kP2225ChunkBodyBudget ? Status::Converted : Status::TooLarge;
}

// v671 wire shape: gophertunnel 2fcfd735, packet/level_chunk.go. Rebuild
// the old envelope rather than copying the p2225 optional/count/cache flags.
template <class Project>
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP671LevelChunkWithProjection(
    std::string_view body, std::string& output, const Project& projectBlock) {
    using Status = P2225ChunkConversionStatus;
    if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
    const auto level = detail::ReadP2225LevelChunk(body);
    if (!level) return Status::Malformed;
    if (level->cached || !level->hashes.empty() || level->biome_update) return Status::Unsupported;
    detail::ChunkCursor coordinates(level->position);
    const auto x = coordinates.Signed32();
    const auto z = coordinates.Signed32();
    const auto dimension = coordinates.Signed32();
    if (!coordinates.Finished()) return Status::Malformed;
    if (dimension < 0 || static_cast<std::size_t>(dimension) >= detail::kP671ChunkBounds.size())
        return Status::Unsupported;
    const auto bounds = detail::kP671ChunkBounds[static_cast<std::size_t>(dimension)];
    if (level->count > bounds.sectionCount ||
        (level->limit && (level->count != 0 || *level->limit > static_cast<std::int32_t>(bounds.sectionCount))))
        return Status::Unsupported;

    auto remaining = level->payload;
    std::string payload;
    payload.reserve(remaining.size());
    for (std::uint32_t index = 0; index < level->count; ++index) {
        const auto storage = NetworkSubChunkView::readPrefix(remaining);
        if (!storage || storage->absoluteY() != bounds.minimumSection + static_cast<std::int32_t>(index))
            return Status::Malformed;
        std::string projected;
        bool unmapped = false;
        const auto project = [&unmapped, &projectBlock](std::uint32_t sourceId) {
            auto target = projectBlock(sourceId);
            unmapped |= !target.has_value();
            return target;
        };
        if (!storage->rewritePalettePrefix(project, projected) || unmapped) return Status::Unsupported;
        if (!detail::AppendChunkBytes(payload, projected)) return Status::TooLarge;
        remaining.remove_prefix(storage->consumedBytes());
    }
    if (const auto status = detail::WriteP671LevelChunkBiomes(remaining, bounds.sectionCount, payload);
        status != Status::Converted) return status;

    std::string converted;
    detail::AppendChunkSigned(converted, x);
    detail::AppendChunkSigned(converted, z);
    detail::AppendChunkSigned(converted, dimension);
    // In p2225 the limit is a count. v671's limited sentinel takes the
    // index of the highest occupied section (Mojang SubChunk guide).
    // No occupied sections has no old index: write a full all-air column.
    if (level->limit == -1) {
        wire::appendVarUInt32(converted, 0xffffffffU);
    } else if (level->limit && *level->limit > 0) {
        wire::appendVarUInt32(converted, 0xfffffffeU);
        // A standard dimension has at most 24 sections. The high U16 byte is zero.
        converted.push_back(static_cast<char>(*level->limit - 1));
        converted.push_back('\0');
    } else {
        wire::appendVarUInt32(converted, level->count);
    }
    converted.push_back('\0'); // Cache disabled: 671 has no cache list field here.
    wire::appendVarUInt32(converted, static_cast<std::uint32_t>(payload.size()));
    if (!detail::AppendChunkBytes(converted, payload)) return Status::TooLarge;
    output.swap(converted);
    return Status::Converted;
}

} // namespace detail

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225LevelChunkToP671(
    std::string_view body, std::string& output) {
    return detail::ConvertP671LevelChunkWithProjection(body, output, ProjectP2225TerrainToP671);
}

} // namespace magicstar::packet_adapters
