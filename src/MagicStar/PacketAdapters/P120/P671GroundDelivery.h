#pragma once

#include <array>
#include <bit>
#include <limits>
#include <optional>

#include "MagicStar/PacketAdapters/P120/P671LevelChunk.h"
#include "MagicStar/PacketAdapters/P120/P671LargeFernTerrain.h"
#include "MagicStar/PacketAdapters/P120/P671DandelionTerrain.h"
#include "MagicStar/PacketAdapters/P120/P671SpawnerBlockEntity.h"

namespace magicstar::packet_adapters::detail {

// Only used by the server terrain egress, not generic palette bindings,
// inventory item forms, inverse actions, or the modern world state.
[[nodiscard]] inline std::optional<std::uint32_t> ProjectP671ReviewedExactTerrain(
    std::uint32_t sourceId, P671OrdinaryGroundNetworkIds mode) {
    if (const auto exact = ProjectP2225TerrainToP671WithLargeFern(sourceId, mode)) return exact;
    return ProjectP2225DandelionTerrainToP671(sourceId, mode);
}

struct P671GroundSubChunkTarget : P671SubChunkTarget {
    [[nodiscard]] static std::optional<std::string> ProjectReviewedTail(
        const P2225SubChunkHeaderView& header, const P2225SubChunkEntryView& entry,
        const NetworkSubChunkView& storage, std::string_view wholeTail,
        P120ReviewedSpawnerObservation* observed = nullptr) {
        constexpr std::size_t maxSpawnerRootBytes = 512;
        if (header.cached || header.dimension != 0 || header.center.size() != 12 ||
            entry.result != 1 || !entry.payload || entry.offsets.size() != 3 || entry.blob ||
            wholeTail.empty() || wholeTail.size() > maxSpawnerRootBytes) return std::nullopt;
        std::array<std::int32_t, 3> section{};
        for (std::size_t axis = 0; axis < section.size(); ++axis) {
            const auto center = std::bit_cast<std::int32_t>(wire::little32(header.center.substr(axis * 4, 4)));
            const auto offset = std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(entry.offsets[axis]));
            const auto absolute = static_cast<std::int64_t>(center) + offset;
            if (absolute < std::numeric_limits<std::int32_t>::min() ||
                absolute > std::numeric_limits<std::int32_t>::max()) return std::nullopt;
            section[axis] = static_cast<std::int32_t>(absolute);
        }
        std::string translated;
        // The entire suffix must be exactly one verified record. The exact
        // EOF guard also rejects a second root, mixed chest/spawner, or junk.
        if (!ProjectP2225MobSpawnerForP671(wholeTail, storage, section, header.dimension,
                P671OrdinaryGroundNetworkIds::StateHashes, translated, observed)) return std::nullopt;
        return translated;
    }

    static std::uint32_t RejectionReasons(const P2225SubChunkEntryView& entry,
                                          const NetworkSubChunkView* storage) {
        auto reasons = P671SubChunkTarget::RejectionReasons(entry, storage);
        // 671 has one height map. Keep the native primary map and omit
        // the second only if absent or proven equal by both type and rows.
        // In particular, do not guess the source of the modern AllCopied
        // marker or discard independently different render heights.
        const auto& primary = entry.maps[0];
        const auto& render = entry.maps[1];
        const bool identical = render.type <= 3 && render.type == primary.type &&
                               render.rows == primary.rows;
        if ((render.type != 0 || render.rows) && !identical) reasons |= 2U;
        return reasons;
    }
};

} // namespace magicstar::packet_adapters::detail

namespace magicstar::packet_adapters {

// Only the three reviewed outbound terrain shapes, using the same exact
// typed soil and fern reversals. No global palette alias or inventory
// transaction encoding is enabled. One #174 spawner can retain its proved
// legacy NBT; block entities in inline #58 stay unsupported. This requires
// the sent hash mode.
[[nodiscard]] inline P2225ChunkConversionStatus ProjectP2225P671ServerGroundTerrain(
    std::uint32_t packetId, std::string_view body, std::string& output, P671OrdinaryGroundNetworkIds publishedMode) {
    using Status = P2225ChunkConversionStatus;
    if (publishedMode != P671OrdinaryGroundNetworkIds::StateHashes) return Status::Unsupported;
    if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
    const auto project = [publishedMode](std::uint32_t id) {
        return detail::ProjectP671ReviewedExactTerrain(id, publishedMode);
    };
    switch (packetId) {
    case 21:
        return detail::ConvertBlockUpdate<detail::SingleHeightMapChunkTarget>(21U, body, output, project);
    case 58:
        return detail::ConvertP671LevelChunkWithProjection(body, output, project);
    case 174: {
        detail::ChunkCursor cursor(body);
        const auto header = detail::ReadP2225SubChunkHeader(cursor);
        if (!cursor.Valid()) return Status::Malformed;
        if (header.cached || header.dimension < 0 ||
            static_cast<std::size_t>(header.dimension) >= detail::kP671ChunkBounds.size() ||
            header.count == 0 || header.count > 1024) return Status::Unsupported;
        return detail::ConvertP671SubChunkWithProjection<detail::P671GroundSubChunkTarget>(body, output, project);
    }
    default:
        return Status::Unsupported;
    }
}

} // namespace magicstar::packet_adapters
