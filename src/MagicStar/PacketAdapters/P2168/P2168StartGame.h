#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_START_GAME_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_START_GAME_H_

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P2225/P2225StartGameReader.h"

namespace magicstar::packet_adapters {

using P2168DefinitionSha256 = detail::P2225DefinitionSha256;

struct P2225StartGameSourceMetadata {
  std::uint64_t checksum = 0;
  std::uint32_t block_properties = 0;
  bool hashes = false;
  bool client_generation = false;
  std::string base_game_version;
};

namespace detail {

[[nodiscard]] inline StartGameConversionStatus Decode2225StartGameFor2168(
    std::string_view body, StartGameSnapshot& snapshot) {
  auto status = Decode2225StartGame(body, snapshot);
  if (status != StartGameConversionStatus::Converted) return status;

  constexpr std::uint8_t kEditorAchievementsMigration = 1;
  constexpr std::int32_t kEditorProject = 1;
  constexpr std::int32_t kMatchWorldType = 0;
  // The retained settings already disable achievements and require the
  // client's join intent to match this Editor project.
  const bool can_omit_editor_migration =
      snapshot.editor_migration == kEditorAchievementsMigration &&
      snapshot.achievements_disabled && snapshot.editor_world_type == kEditorProject &&
      snapshot.server_editor_connection_policy == kMatchWorldType;
  if ((snapshot.editor_migration != 0 && !can_omit_editor_migration) ||
      (snapshot.join && snapshot.join->presence && !snapshot.join->presence->rich_id)) {
    return StartGameConversionStatus::UnsupportedWorld;
  }
  return status;
}

// Expects a snapshot accepted by Decode2225StartGameFor2168.
[[nodiscard]] inline std::string Encode2168StartGame(
    const StartGameSnapshot& snapshot, const StartGameTargetWorld& target) {
  StartGameWriter writer;
  WriteStartGameWorld(writer, snapshot, target);
  writer.boolean(snapshot.join.has_value());
  if (snapshot.join) {
    const auto& join = *snapshot.join;
    WriteStartGameGatheringAndStore(writer, join);
    writer.boolean(join.presence.has_value());
    if (join.presence) {
      // The earlier presence layout carries two optional names before its rich ID.
      writer.boolean(false);
      writer.boolean(false);
      writer.string(join.presence->rich_id.value());
    }
  }
  WriteStartGameIds(writer, snapshot);
  return std::move(writer.bytes);
}

}  // namespace detail

[[nodiscard]] inline StartGameConversionStatus ConvertP2225StartGameToP2168(
    std::string_view body, std::string& output) {
  detail::StartGameSnapshot snapshot;
  auto status = detail::Decode2225StartGameFor2168(body, snapshot);
  if (status != StartGameConversionStatus::Converted) return status;
  auto converted = detail::Encode2168StartGame(
      snapshot, {snapshot.block_properties, snapshot.checksum, snapshot.client_generation});
  output.swap(converted);
  return StartGameConversionStatus::Converted;
}

// The caller independently verifies the actual native source registry.
[[nodiscard]] inline StartGameConversionStatus
ConvertP2225StartGameToP2168Vanilla(
    std::string_view body, std::string& output,
    P2225StartGameSourceMetadata& source_metadata,
    P2168DefinitionSha256 sha256 = nullptr) {
  detail::StartGameSnapshot snapshot;
  auto status = detail::Decode2225StartGameFor2168(body, snapshot);
  if (status != StartGameConversionStatus::Converted) return status;
  if (snapshot.base_game_version != "*" || !snapshot.hashes) {
    return StartGameConversionStatus::UnsupportedWorld;
  }
  // The 98 known definitions cover 1417 states absent from the p2168 registry.
  // Its terrain adapter already projects them.
  constexpr std::string_view source_definitions_sha256 =
      "1e7e585257e8f57e4bf29f8c84f8b43683b007772ace91355302f0a22897d247";
  if (!snapshot.block_properties.empty() &&
      detail::P2225VanillaDefinitionDigest(snapshot.block_properties, sha256) !=
          source_definitions_sha256) {
    return StartGameConversionStatus::UnsupportedWorld;
  }
  P2225StartGameSourceMetadata metadata{
      snapshot.checksum, static_cast<std::uint32_t>(snapshot.block_properties.size()),
      snapshot.hashes, snapshot.client_generation, snapshot.base_game_version};
  // Frozen actual-world oracle: LL 26.40.6 / BDS 1.26.40.8, target p2168.
  auto converted = detail::Encode2168StartGame(snapshot, {{}, 2895848103575852611ULL, false});
  output.swap(converted);
  source_metadata = std::move(metadata);
  return StartGameConversionStatus::Converted;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_START_GAME_H_
