#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/P120OverworldSubChunk.h"
#include "MagicStar/PacketAdapters/P120/P120UndimensionedOverworldChunk.h"
#include "MagicStar/PacketAdapters/P120/P589OrdinaryGround.h"
#include "MagicStar/PacketAdapters/P120/P594OrdinaryGround.h"
#include "MagicStar/PacketAdapters/P120/P618OrdinaryGround.h"
#include "MagicStar/PacketAdapters/P120/P622OrdinaryGround.h"
#include "MagicStar/PacketAdapters/P120/P630OrdinaryGround.h"
#include "MagicStar/PacketAdapters/P120/P649ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P120/P649OrdinaryGround.h"
#include "MagicStar/PacketAdapters/P120/P662ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P120/P662OrdinaryGround.h"

namespace magicstar::packet_adapters {

[[nodiscard]] constexpr bool IsP120OrdinaryGroundTerrainPacket(std::uint32_t packetId) {
    return packetId == 21 || packetId == 58 || packetId == 174;
}

namespace detail {

// Ordinary #21 is six bounded scalars. Keep the exact old world checks
// and the original X/Z/flags/layer bytes without starting another cursor.
template<class Project>
[[nodiscard]] inline P2225ChunkConversionStatus ProjectP120GroundBlockUpdateOnce(
    std::string_view body, std::string& output, Project project) {
    using Status = P2225ChunkConversionStatus;
    if (body.size() > 30) return Status::Malformed;
    ChunkCursor cursor(body);
    (void)cursor.Signed32();
    const auto yStart = cursor.Offset();
    const auto y = cursor.Signed32();
    const auto zStart = cursor.Offset();
    (void)cursor.Signed32();
    const auto zEnd = cursor.Offset();
    const auto source = cursor.Var32();
    const auto tail = cursor.Offset();
    const auto flags = cursor.Var32();
    const auto layer = cursor.Var32();
    if (!cursor.Finished()) return Status::Malformed;
    if (y < -64 || y > 319 || (flags & ~0xFU) != 0 || layer > 1) return Status::Unsupported;
    const auto mapped = project(source);
    if (!mapped) return Status::Unsupported;

    std::string converted(body.substr(0, yStart));
    AppendP924BlockY(converted, y);
    converted.append(body.substr(zStart, zEnd - zStart));
    wire::appendVarUInt32(converted, *mapped);
    converted.append(body.substr(tail));
    // The bounded scalars above produce at most 22 bytes. No shared cache.
    output.swap(converted);
    return Status::Converted;
}

// Supply the selected family's exact palette to the already verified
// old X/Z-only #58 and uncached single-map #174. The native receiver must
// have committed this specific published mode for the same generation.
template<auto Project, auto RequiredMode>
[[nodiscard]] inline P2225ChunkConversionStatus ProjectP120UndimensionedGroundTerrain(
    std::uint32_t id, std::string_view body, std::string& output,
    decltype(RequiredMode) publishedMode, P120UndimensionedChunkForm* form) {
    using Status = P2225ChunkConversionStatus;
    if (publishedMode != RequiredMode) return Status::Unsupported;
    const auto project = [publishedMode](std::uint32_t source) { return Project(source, publishedMode); };
    switch (id) {
    case 21:
        return ProjectP120GroundBlockUpdateOnce(body, output, project);
    case 58:
        return ConvertP120UndimensionedOverworldChunk(body, output, project, form);
    case 174:
        return ConvertP120UncachedOverworldSubChunk(body, output, project);
    default:
        return Status::Unsupported;
    }
}

struct P662GroundSubChunkTarget : P662SubChunkTarget {
    static std::uint32_t RejectionReasons(const P2225SubChunkEntryView& entry,
                                          const NetworkSubChunkView* storage) {
        auto reasons = P662SubChunkTarget::RejectionReasons(entry, storage);
        if (entry.maps[1].type != 0 || entry.maps[1].rows) reasons |= 2U;
        return reasons;
    }
};

} // namespace detail

[[nodiscard]] inline P2225ChunkConversionStatus ProjectP2225P589ServerGroundTerrain(
    std::uint32_t id, std::string_view body, std::string& output, P589TerrainNetworkIds publishedMode,
    P120UndimensionedChunkForm* form = nullptr) {
    return detail::ProjectP120UndimensionedGroundTerrain<ProjectP2225TerrainToP589WithOrdinaryGround,
        P589TerrainNetworkIds::PaletteOrdinals>(
            id, body, output, publishedMode, form);
}

[[nodiscard]] inline P2225ChunkConversionStatus ProjectP2225P594ServerGroundTerrain(
    std::uint32_t id, std::string_view body, std::string& output, P594TerrainNetworkIds publishedMode,
    P120UndimensionedChunkForm* form = nullptr) {
    return detail::ProjectP120UndimensionedGroundTerrain<ProjectP2225TerrainToP594WithOrdinaryGround,
        P594TerrainNetworkIds::PaletteOrdinals>(
            id, body, output, publishedMode, form);
}

[[nodiscard]] inline P2225ChunkConversionStatus ProjectP2225P618ServerGroundTerrain(
    std::uint32_t id, std::string_view body, std::string& output, P618TerrainNetworkIds publishedMode,
    P120UndimensionedChunkForm* form = nullptr) {
    return detail::ProjectP120UndimensionedGroundTerrain<ProjectP2225TerrainToP618WithOrdinaryGround,
        P618TerrainNetworkIds::StateHashes>(
            id, body, output, publishedMode, form);
}

[[nodiscard]] inline P2225ChunkConversionStatus ProjectP2225P622ServerGroundTerrain(
    std::uint32_t id, std::string_view body, std::string& output, P622TerrainNetworkIds publishedMode,
    P120UndimensionedChunkForm* form = nullptr) {
    return detail::ProjectP120UndimensionedGroundTerrain<ProjectP2225TerrainToP622WithOrdinaryGround,
        P622TerrainNetworkIds::StateHashes>(
            id, body, output, publishedMode, form);
}

[[nodiscard]] inline P2225ChunkConversionStatus ProjectP2225P630ServerGroundTerrain(
    std::uint32_t id, std::string_view body, std::string& output, P630TerrainNetworkIds publishedMode,
    P120UndimensionedChunkForm* form = nullptr) {
    return detail::ProjectP120UndimensionedGroundTerrain<ProjectP2225TerrainToP630WithOrdinaryGround,
        P630TerrainNetworkIds::StateHashes>(
            id, body, output, publishedMode, form);
}

[[nodiscard]] inline P2225ChunkConversionStatus ProjectP2225P649ServerGroundTerrain(
    std::uint32_t id, std::string_view body, std::string& output, P649TerrainNetworkIds publishedMode) {
    using Status = P2225ChunkConversionStatus;
    if (publishedMode != P649TerrainNetworkIds::PaletteOrdinals) return Status::Unsupported;
    const auto project = [publishedMode](std::uint32_t source) {
        return ProjectP2225TerrainToP649WithOrdinaryGround(source, publishedMode);
    };
    switch (id) {
    case 21:
        return detail::ProjectP120GroundBlockUpdateOnce(body, output, project);
    case 58:
        return detail::ConvertP649LevelChunkWithProjection(body, output, project);
    case 174:
        return detail::ConvertP120UncachedOverworldSubChunk(body, output, project);
    default:
        return Status::Unsupported;
    }
}

[[nodiscard]] inline P2225ChunkConversionStatus ProjectP2225P662ServerGroundTerrain(
    std::uint32_t id, std::string_view body, std::string& output, P662OrdinaryGroundNetworkIds publishedMode) {
    using Status = P2225ChunkConversionStatus;
    if (publishedMode != P662OrdinaryGroundNetworkIds::StateHashes) return Status::Unsupported;
    const auto project = [publishedMode](std::uint32_t source) {
        return ProjectP2225TerrainToP662WithOrdinaryGround(source, publishedMode);
    };
    switch (id) {
    case 21:
        return ConvertP2225BlockUpdateToP662WithOrdinaryGround(body, output, publishedMode);
    case 58:
        // 662 has the same independently verified dimensioned #58 wire
        // layout and biome IDs as 671, but takes only the 662 block map.
        return detail::ConvertP671LevelChunkWithProjection(body, output, project);
    case 174: {
        if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
        detail::ChunkCursor cursor(body);
        const auto header = detail::ReadP2225SubChunkHeader(cursor);
        if (!cursor.Valid()) return Status::Malformed;
        if (header.cached || header.dimension < 0 ||
            static_cast<std::size_t>(header.dimension) >= detail::kP671ChunkBounds.size() ||
            header.count == 0 || header.count > 1024) return Status::Unsupported;
        return detail::ConvertP671SubChunkWithProjection<detail::P662GroundSubChunkTarget>(body, output, project);
    }
    default:
        return Status::Unsupported;
    }
}

} // namespace magicstar::packet_adapters
