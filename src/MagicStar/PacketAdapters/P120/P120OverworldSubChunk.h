#pragma once

#include "MagicStar/PacketAdapters/P120/P671LevelChunk.h"
#include "MagicStar/PacketAdapters/P120/P671PostPackControl.h"

namespace magicstar::packet_adapters::detail {

inline constexpr auto kP120SubChunkOverworld = kP671ChunkBounds[0];
inline constexpr auto kP120SubChunkMaxY = kP120SubChunkOverworld.minimumSection +
    static_cast<std::int32_t>(kP120SubChunkOverworld.sectionCount) - 1;

// 630 and 649 independently agree on the uncached single-height-map
// envelope, including the length for all-air results. Never share their
// target palettes or a LevelChunk (#58) frame.
struct P120UncachedOverworldSubChunkTarget : SingleHeightMapChunkTarget {
    static std::uint32_t RejectionReasons(const P2225SubChunkEntryView& entry,
                                          const NetworkSubChunkView* storage) {
        auto reasons = SingleHeightMapChunkTarget::RejectionReasons(entry);
        if (entry.maps[0].type > 3 || entry.maps[1].type != 0 || entry.maps[1].rows) reasons |= 2U;
        const auto payload = entry.payload.value_or(std::string_view{});
        if (entry.result == 1) {
            if (!storage || storage->consumedBytes() != payload.size() ||
                storage->absoluteY() < kP120SubChunkOverworld.minimumSection ||
                storage->absoluteY() > kP120SubChunkMaxY) reasons |= 4U;
        } else if (!payload.empty()) {
            reasons |= 4U;
        }
        return reasons;
    }
};

template<class Target = P120UncachedOverworldSubChunkTarget, class Map>
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP120UncachedOverworldSubChunk(
    std::string_view body, std::string& output, Map project) {
    using Status = P2225ChunkConversionStatus;
    if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
    ChunkCursor cursor(body);
    const auto header = ReadP2225SubChunkHeader(cursor);
    if (!cursor.Valid()) return Status::Malformed;
    if (header.cached || header.dimension != 0 || header.count == 0 || header.count > 1024)
        return Status::Unsupported;
    bool allExact = true;
    const auto map = [&](std::uint32_t source) {
        const auto value = project(source);
        allExact &= value.has_value();
        return value;
    };
    std::string projected;
    const auto status = ConvertSubChunk<Target>(
        body, projected, nullptr, nullptr, map);
    if (status != Status::Converted) return status;
    if (!allExact) return Status::Unsupported;
    output.swap(projected);
    return Status::Converted;
}

[[nodiscard]] inline bool ProjectP120OverworldSubChunkRequestToP2225(
    std::string_view frame, std::string& output) {
    ChunkCursor cursor(frame);
    if (cursor.Var32() != 175 || cursor.Signed32() != 0 || !cursor.Valid()) return false;
    return ProjectP671SubChunkRequestToP2225(frame, output);
}

} // namespace magicstar::packet_adapters::detail
