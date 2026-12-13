#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225ChunkReader.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kRequestChunkRadiusPacket = 69;
inline constexpr std::uint32_t kChunkRadiusUpdatedPacket = 70;
inline constexpr std::uint32_t kNetworkChunkPublisherUpdatePacket = 121;

[[nodiscard]] inline bool ValidateSharedChunkRadiusRequest(std::string_view body) {
  detail::ChunkCursor cursor(body);
  const auto radius = cursor.Signed32();
  (void)cursor.Byte();
  return cursor.Finished() && radius > 0;
}

[[nodiscard]] inline bool ValidateSharedChunkRadiusUpdated(std::string_view body) {
  detail::ChunkCursor cursor(body);
  const auto radius = cursor.Signed32();
  return cursor.Finished() && radius >= 0;
}

// The 944, 975 and 1001 entries have the same offsets and fixed-width count
// as 2225. Enforce the receiving codec's saved-chunk limit before forwarding.
[[nodiscard]] inline P2225ChunkConversionStatus ForwardLegacyChunkPublisherUpdateToP2225(
    std::string_view body, std::string& output) {
  using Status = P2225ChunkConversionStatus;
  constexpr std::uint32_t saved_chunk_limit = 9216;
  constexpr std::size_t fixed_count_bytes = 4;
  constexpr std::size_t max_body_bytes = 4 * 5 + fixed_count_bytes + saved_chunk_limit * 10;
  if (body.size() > max_body_bytes) return Status::TooLarge;

  detail::ChunkCursor cursor(body);
  for (unsigned axis = 0; axis < 3; ++axis) (void)cursor.Signed32();
  (void)cursor.Var32();  // Radius is in blocks.
  const auto count_bytes = cursor.Take(fixed_count_bytes);
  if (!cursor.Valid()) return Status::Malformed;
  const auto count = wire::little32(count_bytes);
  if (count > saved_chunk_limit) return Status::TooLarge;
  if (count > cursor.Remaining() / 2) return Status::Malformed;
  for (std::uint32_t index = 0; index < count && cursor.Valid(); ++index) {
    (void)cursor.Signed32();
    (void)cursor.Signed32();
  }
  if (!cursor.Finished()) return Status::Malformed;
  std::string validated(body);
  output.swap(validated);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
