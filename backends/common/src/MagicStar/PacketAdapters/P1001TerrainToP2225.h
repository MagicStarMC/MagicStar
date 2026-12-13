#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225ChunkReader.h"

namespace magicstar::packet_adapters {

// Finite request mode carries the biome payload separately from the v9 responses.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP1001LevelChunkToP2225(
    std::string_view body, std::string& output) {
  using Status = P2225ChunkConversionStatus;
  constexpr std::uint32_t finite_request_mode = 0xfffffffeU;
  constexpr std::uint32_t max_subchunk_limit = 64;
  if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;

  detail::ChunkCursor cursor(body);
  for (unsigned axis = 0; axis < 3; ++axis) (void)cursor.Signed32();
  const auto position = body.substr(0, cursor.Offset());
  const auto count = cursor.Var32();
  std::uint32_t highest_subchunk = 0;
  if (count == finite_request_mode) {
    const auto low = cursor.Byte();
    const auto high = cursor.Byte();
    highest_subchunk = low | (static_cast<std::uint32_t>(high) << 8);
  }
  const auto cached = cursor.Boolean();
  if (cached) {
    const auto hash_count = cursor.Var32();
    if (!cursor.Valid() || hash_count > cursor.Remaining() / 8) return Status::Malformed;
    (void)cursor.Take(static_cast<std::size_t>(hash_count) * 8);
  }
  const auto payload_offset = cursor.Offset();
  (void)cursor.Slice();
  if (!cursor.Finished()) return Status::Malformed;
  if (count != finite_request_mode || cached || highest_subchunk > max_subchunk_limit)
    return Status::Unsupported;

  std::string converted(position);
  converted.append("\0\1", 2);  // SubChunkCount and SubChunkLimit presence.
  detail::AppendChunkSigned(converted, static_cast<std::int32_t>(highest_subchunk));
  converted.append(2, '\0');  // CacheEnabled and BlobHashes count.
  if (!detail::AppendChunkBytes(converted, body.substr(payload_offset)) ||
      converted.size() == kP2225ChunkBodyBudget)
    return Status::TooLarge;
  converted.push_back('\0');  // ClientBiomeUpdate.
  output.swap(converted);
  return Status::Converted;
}

// The projector must cover every slot in a supplied v9 palette. Opaque
// block-entity tails need their own conversion contract.
template <class ProjectBlock>
[[nodiscard]] P2225ChunkConversionStatus ConvertP1001SubChunkToP2225(
    std::string_view body, ProjectBlock&& project_block, std::string& output) {
  using Status = P2225ChunkConversionStatus;
  constexpr std::size_t min_source_entry_bytes = 7;
  constexpr std::size_t min_target_entry_bytes = 10;
  constexpr std::size_t map_side = 16;
  constexpr std::size_t source_map_bytes = map_side * map_side;
  constexpr std::size_t target_map_bytes = map_side * (map_side + 1);
  constexpr std::uint8_t success = 1;
  constexpr std::uint8_t success_all_air = 6;
  constexpr std::uint8_t map_has_data = 1;
  constexpr std::uint8_t map_all_copied = 4;

  if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
  detail::ChunkCursor cursor(body);
  const auto cached = cursor.Boolean();
  if (!cursor.Valid()) return Status::Malformed;
  if (cached) return Status::Unsupported;
  const auto dimension = cursor.Signed32();
  std::array<std::int32_t, 3> center{};
  for (auto& coordinate : center) coordinate = cursor.Signed32();
  const auto count_bytes = cursor.Take(4);
  if (!cursor.Valid()) return Status::Malformed;
  const auto count = wire::little32(count_bytes);
  if (count > cursor.Remaining() / min_source_entry_bytes) return Status::Malformed;

  std::string converted(1, '\0');
  detail::AppendChunkSigned(converted, dimension);
  for (const auto coordinate : center)
    detail::AppendChunkFixed32(converted, std::bit_cast<std::uint32_t>(coordinate));
  wire::appendVarUInt32(converted, count);

  for (std::uint32_t index = 0; index < count; ++index) {
    const auto offsets = cursor.Take(3);
    const auto result_code = cursor.Byte();
    const auto payload = cursor.Slice();
    std::array<std::uint8_t, 2> map_types{};
    std::array<std::string_view, 2> height_maps{};
    std::size_t entry_size = min_target_entry_bytes;
    for (std::size_t map = 0; map < height_maps.size(); ++map) {
      map_types[map] = cursor.Byte();
      if (map_types[map] > map_all_copied) return Status::Malformed;
      if (map_types[map] == map_has_data) {
        height_maps[map] = cursor.Take(source_map_bytes);
        entry_size += target_map_bytes;
      }
    }
    if (!cursor.Valid() || result_code > success_all_air) return Status::Malformed;
    if (result_code == 0) return Status::Unsupported;

    const bool contains_payload = result_code == success;
    std::string mapped_payload;
    std::string payload_length;
    if (contains_payload) {
      if (payload.empty()) return Status::Malformed;
      if (payload.front() != 9) return Status::Unsupported;
      const auto subchunk = NetworkSubChunkView::readPrefix(payload);
      const auto relative_y = std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(offsets[1]));
      if (!subchunk || static_cast<std::int64_t>(center[1]) + relative_y != subchunk->absoluteY())
        return Status::Malformed;
      if (subchunk->consumedBytes() != payload.size()) return Status::Unsupported;

      NetworkSubChunkRewriteDiagnostics diagnostics;
      if (!subchunk->rewritePalettes(project_block, mapped_payload, &diagnostics)) {
        if (diagnostics.failure == NetworkSubChunkRewriteFailure::OutputBudget) return Status::TooLarge;
        return Status::Unsupported;
      }
      // The shared rewriter may repair unused slots for other protocol pairs.
      if (diagnostics.failedSlots != 0) return Status::Unsupported;
      wire::appendVarUInt32(payload_length, static_cast<std::uint32_t>(mapped_payload.size()));
      entry_size += payload_length.size() + mapped_payload.size();
    } else if (!payload.empty()) {
      return Status::Unsupported;
    }

    if (entry_size > kP2225ChunkBodyBudget - converted.size()) return Status::TooLarge;
    converted.append(offsets);
    converted.push_back(static_cast<char>(result_code));
    converted.push_back(static_cast<char>(contains_payload));
    converted.append(payload_length);
    converted.append(mapped_payload);
    for (std::size_t map = 0; map < height_maps.size(); ++map) {
      const auto heights = height_maps[map];
      converted.push_back(static_cast<char>(map_types[map]));
      converted.push_back(static_cast<char>(!heights.empty()));
      for (std::size_t row = 0; row < heights.size(); row += map_side) {
        converted.push_back(static_cast<char>(map_side));
        converted.append(heights.substr(row, map_side));
      }
    }
    converted.push_back('\0');  // BlobHash is absent.
  }

  if (!cursor.Finished()) return Status::Malformed;
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
