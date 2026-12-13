#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2168BlockProjectionToP2225.h"
#include "MagicStar/PacketAdapters/P2225ChunkReader.h"

namespace magicstar::packet_adapters {

// The uncached response changes heightmap framing and projects v9 terrain for display.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2168SubChunkToP2225(
    std::string_view body, std::string& output) {
  using Status = P2225ChunkConversionStatus;
  if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;

  detail::ChunkCursor cursor(body);
  const auto header = detail::ReadP2225SubChunkHeader(cursor);
  constexpr std::size_t minEntryBytes = 10;
  if (!cursor.Valid() || header.count > cursor.Remaining() / minEntryBytes)
    return Status::Malformed;
  if (header.cached) return Status::Unsupported;

  std::string converted(cursor.Consumed());
  converted.reserve(body.size());
  for (std::uint32_t index = 0; index < header.count; ++index) {
    const auto entry = detail::ReadP2168SubChunkEntry(cursor);
    if (!entry) return Status::Malformed;
    if (entry->result == 0 || entry->blob) return Status::Unsupported;
    for (const auto& map : entry->maps) {
      if (map.rows.has_value() != (map.type == 1)) return Status::Unsupported;
    }

    const auto payload = entry->payload.value_or(std::string_view{});
    std::string rewritten;
    if (entry->result == 1) {
      if (payload.empty()) return Status::Unsupported;
      const auto storage = NetworkSubChunkView::readPrefix(payload);
      if (!storage) return Status::Malformed;
      // The block-entity suffix shares its encoding. Every palette slot must
      // still be bound, including slots unreachable from the voxel words.
      NetworkSubChunkRewriteDiagnostics diagnostics;
      const auto mapped = storage->rewritePalettes(ProjectP2168TerrainBlockToP2225,
                                                    rewritten, &diagnostics);
      if (diagnostics.failedSlots != 0) return Status::Unsupported;
      if (!mapped) return Status::TooLarge;
    } else if (!payload.empty()) {
      return Status::Unsupported;
    }

    if (!detail::AppendChunkBytes(converted, entry->offsets)) return Status::TooLarge;
    converted.push_back(static_cast<char>(entry->result));
    converted.push_back(static_cast<char>(entry->payload.has_value()));
    if (entry->payload) {
      wire::appendVarUInt32(converted, static_cast<std::uint32_t>(rewritten.size()));
      if (!detail::AppendChunkBytes(converted, rewritten)) return Status::TooLarge;
    }
    for (const auto& map : entry->maps) {
      converted.push_back(static_cast<char>(map.type));
      converted.push_back(static_cast<char>(map.rows.has_value()));
      if (!map.rows) continue;
      for (const auto row : *map.rows) {
        wire::appendVarUInt32(converted, static_cast<std::uint32_t>(row.size()));
        if (!detail::AppendChunkBytes(converted, row)) return Status::TooLarge;
      }
    }
    converted.push_back('\0');
    if (converted.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
  }
  if (!cursor.Finished()) return Status::Malformed;
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
