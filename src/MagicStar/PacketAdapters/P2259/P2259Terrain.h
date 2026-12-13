#pragma once

#include "MagicStar/PacketAdapters/Common/AdapterContract.h"
#include "MagicStar/PacketAdapters/P2225/P2225BlockUpdateConversion.h"
#include "MagicStar/PacketAdapters/P2259/P2259TerrainData.h"

namespace magicstar::packet_adapters::p2259 {

[[nodiscard]] inline bool ProjectTerrain(PacketId id, std::string_view body, std::string& output) {
    using Status = P2225ChunkConversionStatus;
    // 2193 uses the same signed block coordinates and length-prefixed height rows.
    // Override its palette for every path, including the terrain-only disc_press alias.
    using Envelope = detail::P2193ChunkTarget;
    const auto project = [](std::uint32_t source) -> std::optional<std::uint32_t> {
        if (auto row = FindBlockProjectionRow(detail::kP2259TerrainReplacements, source)) return row->target;
        if (detail::findP2225BlockProjectionRow(source)) return source;
        return std::nullopt;
    };
    switch (id) {
    case 21: case 110: case 172:
        return detail::ConvertBlockUpdate<Envelope>(id, body, output, project) == Status::Converted;
    case 174:
        return detail::ConvertSubChunk<Envelope>(body, output, nullptr, nullptr, project) == Status::Converted;
    case 58: {
        if (body.size() > kP2225ChunkBodyBudget) return false;
        const auto view = detail::ReadP2225LevelChunk(body);
        if (!view || view->cached || !view->hashes.empty()) return false;
        // Both protocols carry the final biome-update flag, including in request mode.
        if (view->count == 0) {
            output.assign(body);
            return true;
        }
        std::string converted;
        if (detail::WriteInlineLevelChunk(*view, converted, project) != Status::Converted ||
            converted.size() >= kP2225ChunkBodyBudget) return false;
        converted.push_back(body.back());
        output.swap(converted);
        return true;
    }
    default: return false;
    }
}

} // namespace magicstar::packet_adapters::p2259
