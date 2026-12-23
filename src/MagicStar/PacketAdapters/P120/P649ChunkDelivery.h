#pragma once

#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/P120OverworldSubChunk.h"
#include "MagicStar/PacketAdapters/P120/P649Terrain.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP649LevelChunkPacketId = 58;
inline constexpr std::uint32_t kP649SubChunkPacketId = 174;
inline constexpr std::uint32_t kP649SubChunkRequestPacketId = 175;

namespace detail {

// This prefix never changes dimension; native Overworld sections are -4..19.
// The 649 reference validates the same numeric biome IDs separately.
inline constexpr auto kP649Overworld = kP671ChunkBounds[0];

} // namespace detail

[[nodiscard]] constexpr bool IsP649TerrainBootstrapPacket(std::uint32_t id) {
    switch (id) {
    case 21: case 58: case 70: case 121: case 174: return true;
    default: return false;
    }
}

namespace detail {

// 649 does carry dimension in #58 (630 does not). Rebuild the checked
// uncached envelope and every palette slot in the verified Overworld.
template<class Project>
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP649LevelChunkWithProjection(
    std::string_view body, std::string& output, const Project& projectBlock) {
    using Status = P2225ChunkConversionStatus;
    if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
    const auto view = detail::ReadP2225LevelChunk(body);
    if (!view) return Status::Malformed;
    if (view->cached || !view->hashes.empty() || view->biome_update) return Status::Unsupported;
    detail::ChunkCursor position(view->position);
    (void)position.Signed32();
    (void)position.Signed32();
    const auto dimension = position.Signed32();
    if (!position.Finished()) return Status::Malformed;
    constexpr auto bounds = detail::kP649Overworld;
    if (dimension != 0 || view->count > bounds.sectionCount ||
        (view->limit && (view->count != 0 || *view->limit > static_cast<std::int32_t>(bounds.sectionCount))))
        return Status::Unsupported;

    auto tail = view->payload;
    std::string payload;
    payload.reserve(tail.size());
    for (std::uint32_t index = 0; index < view->count; ++index) {
        const auto section = NetworkSubChunkView::readPrefix(tail);
        if (!section || section->absoluteY() != bounds.minimumSection + static_cast<std::int32_t>(index))
            return Status::Malformed;
        bool allExact = true;
        const auto map = [&](std::uint32_t id) {
            const auto value = projectBlock(id);
            allExact &= value.has_value();
            return value;
        };
        std::string storage;
        if (!section->rewritePalettePrefix(map, storage) || !allExact) return Status::Unsupported;
        if (!detail::AppendChunkBytes(payload, storage)) return Status::TooLarge;
        tail.remove_prefix(section->consumedBytes());
    }
    const auto biomes = detail::WriteP671LevelChunkBiomes(tail, bounds.sectionCount, payload);
    if (biomes != Status::Converted) return biomes;

    std::string projected(view->position);
    if (view->limit == -1) {
        wire::appendVarUInt32(projected, 0xffffffffU);
    } else if (view->limit && *view->limit > 0) {
        wire::appendVarUInt32(projected, 0xfffffffeU);
        projected.push_back(static_cast<char>(*view->limit - 1)); // Highest zero-based index, LE16.
        projected.push_back('\0');
    } else {
        wire::appendVarUInt32(projected, view->count);
    }
    projected.push_back('\0'); // Cache disabled.
    wire::appendVarUInt32(projected, static_cast<std::uint32_t>(payload.size()));
    if (!detail::AppendChunkBytes(projected, payload)) return Status::TooLarge;
    output.swap(projected);
    return Status::Converted;
}

} // namespace detail

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225LevelChunkToP649(
    std::string_view body, std::string& output, P649TerrainNetworkIds publishedMode) {
    if (publishedMode != P649TerrainNetworkIds::PaletteOrdinals) return P2225ChunkConversionStatus::Unsupported;
    return detail::ConvertP649LevelChunkWithProjection(body, output, [publishedMode](std::uint32_t id) {
        return ProjectP2225TerrainToP649(id, publishedMode);
    });
}

// Old uncached #174 uses LE32 count and one height map. Do not forward
// modern blobs, active render maps, block-entity NBT, or unknown palette IDs.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225SubChunkToP649(
    std::string_view body, std::string& output, P649TerrainNetworkIds publishedMode) {
    using Status = P2225ChunkConversionStatus;
    if (publishedMode != P649TerrainNetworkIds::PaletteOrdinals) return Status::Unsupported;
    return detail::ConvertP120UncachedOverworldSubChunk(body, output, [publishedMode](std::uint32_t id) {
        return ProjectP2225TerrainToP649(id, publishedMode);
    });
}

[[nodiscard]] inline P2225ChunkConversionStatus ProjectP2225TerrainBootstrapToP649(
    std::uint32_t id, std::string_view body, std::string& output, P649TerrainNetworkIds publishedMode) {
    using Status = P2225ChunkConversionStatus;
    if (publishedMode != P649TerrainNetworkIds::PaletteOrdinals) return Status::Unsupported;
    if (id == kP649LevelChunkPacketId) return ConvertP2225LevelChunkToP649(body, output, publishedMode);
    if (id == kP649SubChunkPacketId) return ConvertP2225SubChunkToP649(body, output, publishedMode);
    if (body.size() > 32) return Status::Malformed; // The remaining shapes contain only bounded scalars.
    detail::ChunkCursor cursor(body);
    switch (id) {
    case 21: {
        (void)cursor.Signed32();
        const auto y = cursor.Signed32();
        (void)cursor.Signed32();
        (void)cursor.Var32(); // Native block ID; converted by the exact map below.
        const auto flags = cursor.Var32();
        const auto layer = cursor.Var32();
        if (!cursor.Finished()) return Status::Malformed;
        if (y < -64 || y > 319 || (flags & ~0xFU) != 0 || layer > 1) return Status::Unsupported;
        return ConvertP2225BlockUpdateToP649(body, output, publishedMode);
    }
    case 70:
        if (cursor.Signed32() < 0) return Status::Unsupported;
        break;
    case 121: {
        for (unsigned i = 0; i < 3; ++i) (void)cursor.Signed32();
        (void)cursor.Var32();
        const auto savedCount = cursor.Take(4);
        if (!cursor.Valid()) return Status::Malformed;
        if (wire::little32(savedCount) != 0) return Status::Unsupported; // No saved-cache positions.
        break;
    }
    default: return Status::Unsupported;
    }
    if (!cursor.Finished()) return Status::Malformed;
    output.assign(body);
    return Status::Converted;
}

[[nodiscard]] inline bool ProjectP649SubChunkRequestToP2225(std::string_view frame, std::string& output) {
    return detail::ProjectP120OverworldSubChunkRequestToP2225(frame, output);
}

} // namespace magicstar::packet_adapters
