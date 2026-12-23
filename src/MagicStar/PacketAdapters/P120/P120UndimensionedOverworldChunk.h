#pragma once

#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/PacketAdapters/P120/Data/P671BiomeDefinitionsData.h"
#include "MagicStar/PacketAdapters/P120/P671LevelChunk.h"

namespace magicstar::packet_adapters {

enum class P120UndimensionedChunkForm : std::uint8_t { Inline, SubChunksRequested };

namespace detail {

template <class Find>
[[nodiscard]] constexpr bool HasP120SharedNumericBiomes(Find findTargetBiomeId) {
    for (const auto& row : kP671BiomeFacts) {
        const auto id = findTargetBiomeId(row.name);
        if (!id || *id != row.id ||
            !std::binary_search(kP671SharedBiomeIds.begin(), kP671SharedBiomeIds.end(), *id))
            return false;
    }
    return kP671BiomeFacts.size() == kP671SharedBiomeIds.size();
}

// 618/622/630 independently use the same X/Z-only #58 layout and biome encoding.
// Each caller must check its own biome palette and supply its own block
// mapping. Coordinates and dimensions still come from the original 2225 packet.
template<class Project>
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP120UndimensionedOverworldChunk(
    std::string_view body, std::string& output, Project project, P120UndimensionedChunkForm* form) {
    using Status = P2225ChunkConversionStatus;
    if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
    const auto view = detail::ReadP2225LevelChunk(body);
    if (!view) return Status::Malformed;
    if (view->cached || !view->hashes.empty() || view->biome_update) return Status::Unsupported;
    detail::ChunkCursor position(view->position);
    const auto x = position.Signed32();
    const auto z = position.Signed32();
    const auto dimension = position.Signed32();
    if (!position.Finished()) return Status::Malformed;
    constexpr std::int32_t minimumSection = -4;
    constexpr std::uint32_t sectionCount = 24;
    if (dimension != 0 || view->count > sectionCount ||
        (view->limit && (view->count != 0 || *view->limit > static_cast<std::int32_t>(sectionCount))))
        return Status::Unsupported;

    auto tail = view->payload;
    std::string payload;
    payload.reserve(tail.size());
    for (std::uint32_t index = 0; index < view->count; ++index) {
        const auto section = NetworkSubChunkView::readPrefix(tail);
        if (!section || section->absoluteY() != minimumSection + static_cast<std::int32_t>(index))
            return Status::Malformed;
        bool allExact = true;
        const auto map = [&](std::uint32_t id) {
            const auto value = project(id);
            allExact &= value.has_value();
            return value;
        };
        std::string converted;
        if (!section->rewritePalettePrefix(map, converted) || !allExact) return Status::Unsupported;
        if (!detail::AppendChunkBytes(payload, converted)) return Status::TooLarge;
        tail.remove_prefix(section->consumedBytes());
    }
    const auto biomes = detail::WriteP671LevelChunkBiomes(tail, sectionCount, payload);
    if (biomes != Status::Converted) return biomes;

    std::string projected;
    detail::AppendChunkSigned(projected, x);
    detail::AppendChunkSigned(projected, z);
    auto projectedForm = P120UndimensionedChunkForm::Inline;
    if (view->limit == -1) {
        wire::appendVarUInt32(projected, 0xffffffffU);
        projectedForm = P120UndimensionedChunkForm::SubChunksRequested;
    } else if (view->limit && *view->limit > 0) {
        wire::appendVarUInt32(projected, 0xfffffffeU);
        projected.push_back(static_cast<char>(*view->limit - 1)); // Highest relative index, LE16.
        projected.push_back('\0');
        projectedForm = P120UndimensionedChunkForm::SubChunksRequested;
    } else {
        wire::appendVarUInt32(projected, view->count); // Old X/Z-only envelope.
    }
    projected.push_back('\0');
    wire::appendVarUInt32(projected, static_cast<std::uint32_t>(payload.size()));
    if (!detail::AppendChunkBytes(projected, payload)) return Status::TooLarge;
    output.swap(projected);
    if (form) *form = projectedForm;
    return Status::Converted;
}

// Locked 618/622 PocketMine reads MaxRadius as one raw U8. The original
// BDS still decides configured radius and does not receive a guessed form.
[[nodiscard]] inline bool IsP120PrimaryChunkRadiusRequest(std::string_view frame) {
    BootstrapControlFrame control;
    return frame.size() <= 7 && InspectBootstrapControlFrame(frame, control) == BootstrapControlStatus::kValidated &&
           control.packet_id == 69 && control.header == control.packet_id;
}

template <class Write>
[[nodiscard]] inline P2225ChunkConversionStatus ProjectP120UndimensionedOverworldBlockUpdate(
    std::string_view body, std::string& output, Write write) {
    using Status = P2225ChunkConversionStatus;
    if (body.size() > 30) return Status::Malformed;
    ChunkCursor cursor(body);
    (void)cursor.Signed32();
    const auto y = cursor.Signed32();
    (void)cursor.Signed32();
    (void)cursor.Var32();
    const auto flags = cursor.Var32();
    const auto layer = cursor.Var32();
    if (!cursor.Finished()) return Status::Malformed;
    if (y < -64 || y > 319 || (flags & ~0xFU) != 0 || layer > 1) return Status::Unsupported;
    return write(body, output);
}

// Independently code-checked 618/622/630 scalar controls, no cached positions.
[[nodiscard]] inline bool ProjectP120UncachedChunkControl(
    std::uint32_t packetId, std::string_view body, std::string& target) {
    if (body.size() > 24) return false;
    detail::ChunkCursor cursor(body);
    if (packetId == 70) {
        if (cursor.Signed32() < 0) return false;
    } else if (packetId == 121) {
        for (unsigned i = 0; i < 3; ++i) (void)cursor.Signed32();
        (void)cursor.Var32();
        const auto saved = cursor.Take(4);
        if (!cursor.Valid() || wire::little32(saved) != 0) return false;
    } else {
        return false;
    }
    if (!cursor.Finished()) return false;
    target.assign(body);
    return true;
}

} // namespace detail
} // namespace magicstar::packet_adapters
