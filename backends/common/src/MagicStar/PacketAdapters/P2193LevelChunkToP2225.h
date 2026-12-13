#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2193BlockProjectionToP2225.h"
#include "MagicStar/PacketAdapters/P2225ChunkReader.h"

namespace magicstar::packet_adapters {

// The caller supplies a verified 2193-to-2225 network ID binding for inline terrain.
using P2193LevelChunkBlockProjection =
    std::function<std::optional<std::uint32_t>(std::uint32_t)>;

// The shared biome, border and block entity bytes pass through unchanged.
// Inline terrain additionally requires a binding for every v9 palette entry.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2193LevelChunkToP2225(
    std::string_view body, std::string& output,
    const P2193LevelChunkBlockProjection& project_2193_to_2225 = {}) {
  using Status = P2225ChunkConversionStatus;
  if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
  detail::ChunkCursor cursor(body);
  const auto view = detail::ReadLevelChunkEnvelope(cursor);
  // The 2193 body ends at the payload. A 2225 biome flag is trailing data here.
  constexpr std::size_t maxHashBytes = 65 * 8;
  if (!view || !cursor.Finished() || view->hashes.size() > maxHashBytes)
    return Status::Malformed;
  if (view->cached || !view->hashes.empty()) return Status::Unsupported;

  std::string converted;
  if (view->count == 0) {
    if (body.size() == kP2225ChunkBodyBudget) return Status::TooLarge;
    converted.reserve(body.size() + 1);
    converted.append(body);
  } else {
    if (view->limit || !project_2193_to_2225) return Status::Unsupported;

    std::string storages;
    auto tail = view->payload;
    for (std::uint32_t index = 0; index < view->count; ++index) {
      const auto storage = NetworkSubChunkView::readPrefix(tail);
      if (!storage) return Status::Malformed;

      std::string rewritten;
      NetworkSubChunkRewriteDiagnostics diagnostics;
      const auto mapped = storage->rewritePalettePrefix(project_2193_to_2225, rewritten, &diagnostics);
      // The forward renderer may repair unused slots. Here every source ID must have a binding.
      if (diagnostics.failedSlots != 0) return Status::Unsupported;
      if (!mapped || !detail::AppendChunkBytes(storages, rewritten)) return Status::TooLarge;
      tail.remove_prefix(storage->consumedBytes());
    }
    // Biome palettes, border blocks and block entities use the shared wire format.
    if (tail.empty()) return Status::Malformed;
    const auto payloadSize = storages.size() + tail.size();
    converted.append(view->payload_header);
    wire::appendVarUInt32(converted, static_cast<std::uint32_t>(payloadSize));
    const auto framedSize = converted.size() + payloadSize + 1;
    if (framedSize > kP2225ChunkBodyBudget) return Status::TooLarge;
    converted.reserve(framedSize);
    converted.append(storages);
    converted.append(tail);
  }
  converted.push_back('\0');  // ClientBiomeUpdate
  output.swap(converted);
  return Status::Converted;
}

// Select the pinned vanilla terrain registry for offline packet conversion.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2193LevelChunkToP2225WithPinnedTerrain(
    std::string_view body, std::string& output) {
  return ConvertP2193LevelChunkToP2225(body, output, ProjectP2193TerrainBlockToP2225);
}

}  // namespace magicstar::packet_adapters
