#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2193BlockProjectionToP2225.h"
#include "MagicStar/PacketAdapters/P2225ChunkReader.h"

namespace magicstar::packet_adapters {

// The two packet 174 envelopes match. Only v9 terrain uses the display projection.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2193SubChunkToP2225(
    std::string_view body, std::string& output) {
  using Status = P2225ChunkConversionStatus;
  if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;

  detail::ChunkCursor cursor(body);
  const auto header = detail::ReadP2225SubChunkHeader(cursor);
  constexpr std::size_t minEntryBytes = 10;
  if (!cursor.Valid() || header.count > cursor.Remaining() / minEntryBytes)
    return Status::Malformed;
  if (header.cached) return Status::Unsupported;

  std::string converted;
  converted.reserve(body.size());
  std::size_t copied = 0;
  for (std::uint32_t index = 0; index < header.count; ++index) {
    const auto entry = detail::ReadP2225SubChunkEntry(cursor);
    if (!entry) return Status::Malformed;
    if (entry->result == 0 || entry->blob) return Status::Unsupported;
    for (const auto& map : entry->maps) {
      if (map.rows.has_value() != (map.type == 1)) return Status::Unsupported;
    }
    const auto payload = entry->payload.value_or(std::string_view{});
    if (entry->result != 1) {
      if (!payload.empty()) return Status::Unsupported;
      continue;
    }
    if (payload.empty()) return Status::Unsupported;

    const auto storage = NetworkSubChunkView::readPrefix(payload);
    if (!storage) return Status::Malformed;
    std::string rewritten;
    NetworkSubChunkRewriteDiagnostics diagnostics;
    const auto mapped = storage->rewritePalettes(ProjectP2193TerrainBlockToP2225,
                                                  rewritten, &diagnostics);
    // Every slot must be bound, including slots the forward renderer can repair.
    if (diagnostics.failedSlots != 0) return Status::Unsupported;
    if (!mapped) return Status::TooLarge;

    const auto prefix = body.substr(copied, entry->payload_length_offset - copied);
    std::string length;
    wire::appendVarUInt32(length, static_cast<std::uint32_t>(rewritten.size()));
    if (!detail::AppendChunkBytes(converted, prefix) ||
        !detail::AppendChunkBytes(converted, length) ||
        !detail::AppendChunkBytes(converted, rewritten))
      return Status::TooLarge;
    copied = static_cast<std::size_t>(payload.data() - body.data()) + payload.size();
  }
  if (!cursor.Finished()) return Status::Malformed;
  if (!detail::AppendChunkBytes(converted, body.substr(copied)))
    return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline bool ValidateP2225SubChunkRequestForP2193(std::string_view body) {
  return ValidateSubChunkRequestBody(body);
}

}  // namespace magicstar::packet_adapters
