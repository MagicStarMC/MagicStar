#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>

#include "MagicStar/PacketAdapters/P120/P120UnsupportedTerrainAir.h"
#include "MagicStar/PacketAdapters/P120/P671LevelChunk.h"

namespace magicstar::packet_adapters {

struct P120ReadOnlyLeafProjection {
    P2225ChunkConversionStatus status = P2225ChunkConversionStatus::Unsupported;
    bool replacedLeafSlot = false; // Not an acknowledgement or a count of used voxels.
};

namespace detail {

[[nodiscard]] inline constexpr bool P120DrySnapshotSectionFitsBlockAxis(std::int64_t section) noexcept {
    return section >= std::numeric_limits<std::int32_t>::min() / 16 &&
           section <= std::numeric_limits<std::int32_t>::max() / 16;
}

// These preflights apply only to the explicit experiment. They do not relax
// either original converter, substitute opaque tails or invent a baseline
// from a request-mode column. The ordinary writer still checks every field.
[[nodiscard]] inline P2225ChunkConversionStatus CheckP120DryDimensionedInlineLeafSnapshot(std::string_view body) {
    using Status = P2225ChunkConversionStatus;
    const auto level = ReadP2225LevelChunk(body);
    if (!level) return Status::Malformed;
    const auto world = kP671ChunkBounds[0];
    if (level->cached || !level->hashes.empty() || level->biome_update ||
        level->limit || level->count == 0 || level->count > world.sectionCount) return Status::Unsupported;
    ChunkCursor location(level->position);
    const auto x = location.Signed32();
    const auto z = location.Signed32();
    const auto dimension = location.Signed32();
    if (!location.Finished()) return Status::Malformed;
    if (dimension != 0 || !P120DrySnapshotSectionFitsBlockAxis(x) || !P120DrySnapshotSectionFitsBlockAxis(z))
        return Status::Unsupported;
    auto remaining = level->payload;
    for (std::uint32_t i = 0; i < level->count; ++i) {
        const auto storage = NetworkSubChunkView::readPrefix(remaining);
        if (!storage || storage->absoluteY() != world.minimumSection + static_cast<std::int32_t>(i))
            return Status::Malformed;
        if (storage->layerCount() != 1) return Status::Unsupported;
        remaining.remove_prefix(storage->consumedBytes());
    }
    // The independently verified 662/671 writer proves all 24 biome storages and the
    // empty border/entity tail. A #58 header or opaque suffix is not proof.
    std::string verifiedTail;
    return WriteP671LevelChunkBiomes(remaining, world.sectionCount, verifiedTail);
}

template<class SubChunkTarget>
[[nodiscard]] inline P2225ChunkConversionStatus CheckP120DryLeafSubChunkSnapshot(std::string_view body) {
    using Status = P2225ChunkConversionStatus;
    ChunkCursor cursor(body);
    const auto header = ReadP2225SubChunkHeader(cursor);
    if (!cursor.Valid()) return Status::Malformed;
    constexpr std::uint32_t maxEntries = 1024; // Existing 662/671 #174 limit.
    if (header.cached || header.dimension != 0 || header.count == 0 || header.count > maxEntries)
        return Status::Unsupported;
    if (header.count > cursor.Remaining() / 10) return Status::Malformed;
    std::array<std::int32_t, 3> center{};
    for (std::size_t axis = 0; axis < center.size(); ++axis) {
        center[axis] = std::bit_cast<std::int32_t>(wire::little32(header.center.substr(axis * 4, 4)));
    }
    std::array<std::uint32_t, maxEntries> positions{};
    const auto world = kP671ChunkBounds[0];
    for (std::uint32_t i = 0; i < header.count; ++i) {
        const auto entry = ReadP2225SubChunkEntry(cursor);
        if (!entry) return Status::Malformed;
        if (entry->result != 1 || !entry->payload || entry->blob) return Status::Unsupported;
        const auto storage = NetworkSubChunkView::readPrefix(*entry->payload);
        if (!storage) return Status::Malformed;
        if (storage->layerCount() != 1 || storage->consumedBytes() != entry->payload->size() ||
            SubChunkTarget::RejectionReasons(*entry, &*storage) != 0) return Status::Unsupported;

        // Equal relative offsets name the same absolute section in this
        // packet. Validate every axis before collecting this bounded key.
        for (std::size_t axis = 0; axis < center.size(); ++axis) {
            const auto offsetByte = static_cast<std::uint8_t>(entry->offsets[axis]);
            const auto absolute = static_cast<std::int64_t>(center[axis]) + std::bit_cast<std::int8_t>(offsetByte);
            if (axis == 1) {
                if (absolute != storage->absoluteY() || absolute < world.minimumSection ||
                    absolute >= static_cast<std::int64_t>(world.minimumSection) + world.sectionCount)
                    return Status::Malformed;
            } else if (!P120DrySnapshotSectionFitsBlockAxis(absolute)) {
                return Status::Unsupported;
            }
            positions[i] |= std::uint32_t{offsetByte} << (axis * 8);
        }
    }
    if (!cursor.Finished()) return Status::Malformed;
    const auto usedEnd = positions.begin() + header.count;
    std::sort(positions.begin(), usedEnd);
    return std::adjacent_find(positions.begin(), usedEnd) == usedEnd ? Status::Converted : Status::Unsupported;
}


// The preflight always sees dimensioned 2225 input. Each independently
// pinned target supplies its own output writers and mode (including
// undimensioned #58). Client IDs do not choose the map or any trust state.
template<std::uint32_t Protocol, bool TargetHashes, class SubChunkTarget,
    class ExactProject, class InlineWriter, class SubChunkWriter>
[[nodiscard]] inline P120ReadOnlyLeafProjection ProjectP2225P120ReadOnlyDimensionedLeafSnapshot(
    std::uint32_t packetId, std::string_view body, std::string& output,
    ExactProject exactProject, InlineWriter writeInline, SubChunkWriter writeSubChunk) {
    static_assert(((Protocol == 589 || Protocol == 594 || Protocol == 649) && !TargetHashes) ||
                  ((Protocol == 618 || Protocol == 622 || Protocol == 630 ||
                    Protocol == 662 || Protocol == 671) && TargetHashes));
    using Status = P2225ChunkConversionStatus;
    if (packetId != 58 && packetId != 174) return {};
    if (body.size() > kP2225ChunkBodyBudget) return {Status::TooLarge, false};
    const auto checked = packetId == 58 ? CheckP120DryDimensionedInlineLeafSnapshot(body)
                                        : CheckP120DryLeafSubChunkSnapshot<SubChunkTarget>(body);
    if (checked != Status::Converted) return {checked, false};
    bool replacedLeafSlot = false;
    const auto project = [&](std::uint32_t sourceId) {
        if (const auto exact = exactProject(sourceId)) return exact;
        auto air = ProjectP2225ReviewedP120Air(sourceId, Protocol, TargetHashes, P120ReviewedAirContext{0, 0, 1, true});
        replacedLeafSlot |= air.has_value();
        return air;
    };
    const auto status = packetId == 58 ? writeInline(body, output, project) : writeSubChunk(body, output, project);
    return {status, status == Status::Converted && replacedLeafSlot};
}

template<std::uint32_t Protocol, class SubChunkTarget, class ExactProject>
[[nodiscard]] inline P120ReadOnlyLeafProjection ProjectP2225P120ReadOnlyHashedLeafSnapshot(
    std::uint32_t packetId, std::string_view body, std::string& output, ExactProject exactProject) {
    return ProjectP2225P120ReadOnlyDimensionedLeafSnapshot<Protocol, true, SubChunkTarget>(
        packetId, body, output, exactProject,
        [](std::string_view b, std::string& out, const auto& project) {
            return ConvertP671LevelChunkWithProjection(b, out, project);
        },
        [](std::string_view b, std::string& out, const auto& project) {
            return ConvertP671SubChunkWithProjection<SubChunkTarget>(b, out, project);
        });
}

} // namespace detail
} // namespace magicstar::packet_adapters
