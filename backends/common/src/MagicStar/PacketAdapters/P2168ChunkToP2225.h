#pragma once

#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225ChunkConversion.h"
#include "MagicStar/PacketAdapters/P2225ChunkReader.h"

namespace magicstar::packet_adapters {

// Only the finite, uncached subchunk request mode has a verified shared payload.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2168LevelChunkToP2225(
    std::string_view body, std::string& output) {
  using Status = P2225ChunkConversionStatus;
  if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
  detail::ChunkCursor cursor(body);
  const auto view = detail::ReadLevelChunkEnvelope(cursor);
  if (!view || !cursor.Finished()) return Status::Malformed;
  if (view->count != 0 || !view->limit || *view->limit < 0 || view->cached ||
      !view->hashes.empty())
    return Status::Unsupported;
  if (body.size() == kP2225ChunkBodyBudget) return Status::TooLarge;

  std::string converted;
  converted.reserve(body.size() + 1);
  converted.append(body);
  converted.push_back('\0');  // ClientBiomeUpdate
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline bool ValidateP2225SubChunkRequestForP2168(
    std::string_view body) {
  return ValidateSubChunkRequestBody(body);
}

}  // namespace magicstar::packet_adapters
