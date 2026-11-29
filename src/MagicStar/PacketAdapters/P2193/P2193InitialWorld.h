#ifndef MAGICSTAR_PACKET_ADAPTERS_P2193_INITIAL_WORLD_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2193_INITIAL_WORLD_H_

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "MagicStar/PacketAdapters/P2225/P2225ChunkReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225DimensionDataReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225StartGameReader.h"

namespace magicstar::packet_adapters {

namespace detail {

[[nodiscard]] inline StartGameConversionStatus Decode2225StartGameFor2193(
    std::string_view body, StartGameSnapshot& snapshot) {
  auto status = Decode2225StartGame(body, snapshot);
  if (status != StartGameConversionStatus::Converted) return status;
  // p2225 defines Legacy (0) and EditorAchievements (1). Only Legacy has
  // the pre-migration behavior understood by the p2193 client.
  if (snapshot.editor_migration > 1)
    return StartGameConversionStatus::InvalidCanonicalBody;
  if (snapshot.editor_migration != 0)
    return StartGameConversionStatus::UnsupportedWorld;
  return StartGameConversionStatus::Converted;
}

// BDS may enumerate the same definitions in a different order on each run.
// These are the lexicographic name ranks in the captured 2193 wire order.
inline constexpr std::array<std::uint8_t, 98> kP2193DefinitionOrder{
    0, 3, 5, 97, 11, 74, 9, 32, 13, 17, 19, 90, 96, 20, 22, 34, 31, 35, 36, 37,
    38, 54, 15, 85, 39, 40, 6, 43, 16, 46, 30, 25, 47, 68, 55, 48, 28, 58, 14, 49,
    8, 21, 76, 56, 10, 44, 63, 51, 73, 61, 57, 29, 66, 62, 75, 65, 59, 89, 67, 71,
    53, 4, 72, 70, 12, 27, 78, 69, 41, 45, 80, 23, 82, 81, 77, 2, 33, 83, 64, 93,
    94, 86, 18, 42, 60, 1, 7, 87, 50, 92, 91, 88, 24, 52, 84, 26, 79, 95};

inline void OrderP2193BlockDefinitions(std::vector<StartGameBlockDefinition>& properties) {
  std::ranges::sort(properties, {}, &StartGameBlockDefinition::name);
  std::vector<StartGameBlockDefinition> ordered;
  ordered.reserve(kP2193DefinitionOrder.size());
  for (auto index : kP2193DefinitionOrder) ordered.push_back(std::move(properties[index]));
  properties = std::move(ordered);
}

[[nodiscard]] inline std::string Encode2193StartGame(
    const StartGameSnapshot& snapshot, const StartGameTargetWorld& target) {
  StartGameWriter writer;
  WriteStartGameWorld(writer, snapshot, target);
  writer.boolean(snapshot.join.has_value());
  if (snapshot.join) {
    const auto& join = *snapshot.join;
    WriteStartGameGatheringAndStore(writer, join);
    writer.boolean(join.presence.has_value());
    if (join.presence) writer.optionalString(join.presence->rich_id);
  }
  WriteStartGameIds(writer, snapshot);
  return std::move(writer.bytes);
}

}  // namespace detail

[[nodiscard]] inline StartGameConversionStatus ConvertP2225StartGameToP2193(
    std::string_view body, std::string& output) {
  detail::StartGameSnapshot snapshot;
  auto status = detail::Decode2225StartGameFor2193(body, snapshot);
  if (status != StartGameConversionStatus::Converted) return status;
  auto converted = detail::Encode2193StartGame(
      snapshot, {snapshot.block_properties, snapshot.checksum, snapshot.client_generation});
  output.swap(converted);
  return StartGameConversionStatus::Converted;
}

[[nodiscard]] inline StartGameConversionStatus
ConvertP2225VanillaStartGameToP2193(std::string_view body, std::string& output,
                                   detail::P2225DefinitionSha256 sha256) {
  detail::StartGameSnapshot snapshot;
  auto status = detail::Decode2225StartGameFor2193(body, snapshot);
  if (status != StartGameConversionStatus::Converted) return status;
  if (snapshot.base_game_version != "*" ||
      snapshot.checksum != 0x449b4d8291a8c9a2ULL || !snapshot.hashes ||
      snapshot.client_generation)
    return StartGameConversionStatus::UnsupportedWorld;

  constexpr std::string_view shared_definitions_sha256 =
      "f6e06075874c233f0ad1b96b8d5e843775f765f2aa8d83fd8a4359586be67466";
  try {
    auto digest = detail::P2225VanillaDefinitionDigest(snapshot.block_properties, sha256);
    if (!digest) return StartGameConversionStatus::UnsupportedWorld;
    if (*digest != shared_definitions_sha256) {
      detail::OrderP2193BlockDefinitions(snapshot.block_properties);
      if (detail::P2225VanillaDefinitionDigest(snapshot.block_properties, sha256) !=
          shared_definitions_sha256)
        return StartGameConversionStatus::UnsupportedWorld;
    }
  } catch (...) {
    return StartGameConversionStatus::UnsupportedWorld;
  }
  // Native BDS 1.26.50.5 and 1.26.51.1 share this checksum and all 98 definitions.
  auto converted = detail::Encode2193StartGame(
      snapshot, {snapshot.block_properties, 0xe21c8f23f7ac6cd2ULL, snapshot.client_generation});
  output.swap(converted);
  return StartGameConversionStatus::Converted;
}

enum class P2193DimensionDataStatus {
  Converted,
  Malformed,
  Unsupported,
  TooLarge
};

[[nodiscard]] inline P2193DimensionDataStatus ConvertP2225DimensionDataToP2193(
    std::string_view body, std::string& output) {
  using Status = P2193DimensionDataStatus;
  if (body.size() > detail::kP2225DimensionDataBodyBudget) return Status::TooLarge;

  detail::PacketCursor cursor(body);
  const auto count = cursor.count(cursor.var32(), detail::kP2225DimensionDefinitionMinBytes);
  if (!cursor.valid()) return Status::Malformed;
  std::string converted(body.substr(0, cursor.offset()));
  bool custom_clouds = false;
  for (std::uint32_t index = 0; index < count; ++index) {
    const auto definition = detail::ReadP2225DimensionDefinition(cursor, body);
    if (!definition) return Status::Malformed;
    // The v2193 decoder reconstructs (0, false). Other settings cannot
    // round-trip, even when a nonzero height is temporarily hidden.
    if (definition->cloud_height != 0 || definition->render_clouds) custom_clouds = true;
    converted.append(definition->without_clouds);
  }
  if (!cursor.finished()) return Status::Malformed;
  if (custom_clouds) return Status::Unsupported;
  output.swap(converted);
  return Status::Converted;
}

// The payload and blob hashes are opaque here. World delivery also requires
// separately verified target block, biome and cache identities.
[[nodiscard]] inline P2225ChunkConversionStatus
ConvertP2225LevelChunkEnvelopeToP2193(std::string_view body,
                                      std::string& output) {
  using Status = P2225ChunkConversionStatus;
  if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
  auto chunk = detail::ReadP2225LevelChunk(body);
  if (!chunk || chunk->hashes.size() > 65 * sizeof(std::uint64_t))
    return Status::Malformed;
  if (chunk->biome_update) return Status::Unsupported;
  std::string converted(chunk->target_prefix);
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2193_INITIAL_WORLD_H_
