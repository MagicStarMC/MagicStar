#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_START_GAME_READER_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_START_GAME_READER_H_

#include <algorithm>
#include <bit>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/Common/StartGameContract.h"
#include "MagicStar/PacketAdapters/Common/StartGameSnapshot.h"
#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"

namespace magicstar::packet_adapters::detail {

using P2225DefinitionSha256 = std::optional<std::string> (*)(std::string_view);

[[nodiscard]] inline std::optional<std::string> P2225VanillaDefinitionDigest(
    std::span<const StartGameBlockDefinition> properties, P2225DefinitionSha256 sha256) {
  if (properties.size() != 98 || !sha256) return std::nullopt;
  // Canonical lengths and the owned NBT reproduce the count and original rows.
  StartGameWriter writer;
  WriteStartGameBlockProperties(writer, properties);
  if (writer.bytes.size() != 72860) return std::nullopt;
  return sha256(writer.bytes);
}

inline StartGameUuid ReadStartGameUuid(StartGameCursor& cursor) {
  StartGameUuid value{};
  auto bytes = cursor.readBytes(value.size());
  std::ranges::copy(bytes, value.begin());
  return value;
}

inline bool ReadStartGameCompound(StartGameCursor& cursor, std::string_view body,
                                  std::string& compound) {
  const auto start = cursor.offset();
  if (!ReadNetworkNbtCompound(cursor)) return false;
  compound = body.substr(start, cursor.offset() - start);
  return true;
}

inline void ReadStartGameJoinInformation(StartGameCursor& cursor, StartGameJoinInformation& join) {
  if (cursor.boolean()) {
    auto& gathering = join.gathering.emplace();
    gathering.experience_id = ReadStartGameUuid(cursor);
    gathering.experience_name = cursor.readString();
    if (cursor.boolean()) gathering.experience_world_id = ReadStartGameUuid(cursor);
    if (cursor.boolean()) gathering.experience_world_name = cursor.readString();
    gathering.creator_id = cursor.readString();
    if (cursor.boolean()) gathering.target_id = ReadStartGameUuid(cursor);
    if (cursor.boolean()) gathering.scenario_id = cursor.readString();
    if (cursor.boolean()) gathering.server_id = cursor.readString();
  }
  if (cursor.boolean()) {
    auto& store = join.store.emplace();
    store.store_id = cursor.readString();
    store.store_category = cursor.readString();
  }
  if (cursor.boolean()) {
    auto& presence = join.presence.emplace();
    if (cursor.boolean()) presence.rich_id = cursor.readString();
  }
}

struct P2225StartGameSnapshotReader {
  static constexpr bool allows_nil_rule = true;

  StartGameSnapshot& snapshot;
  std::string_view body;

  template <class Member, class Value>
  void Field(Member StartGameSnapshot::* member, Value&& value) {
    snapshot.*member = std::forward<Value>(value);
  }

  void Rule(std::string_view name, bool editable, decltype(StartGameRule::value) value) {
    snapshot.game_rules.push_back({std::string(name), editable, std::move(value)});
  }

  void Experiment(std::string_view name, bool enabled) {
    snapshot.experiments.push_back({std::string(name), enabled});
  }

  bool BlockDefinition(StartGameCursor& cursor, std::string_view name) {
    StartGameBlockDefinition definition;
    definition.name = name;
    if (!ReadStartGameCompound(cursor, body, definition.network_nbt)) return false;
    snapshot.block_properties.push_back(std::move(definition));
    return true;
  }

  bool PlayerProperties(StartGameCursor& cursor) {
    return ReadStartGameCompound(cursor, body, snapshot.player_property_nbt);
  }

  void JoinInformation(StartGameCursor& cursor) {
    if (cursor.boolean()) ReadStartGameJoinInformation(cursor, snapshot.join.emplace());
  }

  // The owned decoder has no streaming output edits.
  static constexpr bool Migration(std::size_t, std::size_t) { return true; }
  static constexpr bool IntegerRule(std::size_t, std::size_t, std::uint32_t) { return true; }
  static constexpr bool Permission(std::size_t, std::size_t, std::uint8_t) { return true; }
  static constexpr bool BlockList(std::size_t, std::size_t, std::uint32_t) { return true; }
  static constexpr bool Checksum(std::size_t, std::size_t) { return true; }
  static constexpr bool GenerationAndLogging(std::size_t, const StartGameCursor&) { return true; }
};

template <class Reader>
[[nodiscard]] inline StartGameConversionStatus VisitHostStartGameThroughJoin(
    int protocol, StartGameCursor& cursor, Reader& reader) {
  using Status = StartGameConversionStatus;
  using Fields = StartGameSnapshot;
  reader.Field(&Fields::entity_unique_id, cursor.signed64());
  reader.Field(&Fields::entity_runtime_id, cursor.var64());
  reader.Field(&Fields::player_game_mode, cursor.signed32());
  reader.Field(&Fields::position, std::array{cursor.finiteFloat(), cursor.finiteFloat(),
                                             cursor.finiteFloat()});
  reader.Field(&Fields::pitch, cursor.finiteFloat());
  reader.Field(&Fields::yaw, cursor.finiteFloat());
  // Consume the fixed groups atomically. A truncated group must leave
  // a legacy edit at the same source offset as the previous bounded skip.
  StartGameCursor seed_and_biome(cursor.readBytes(10));
  reader.Field(&Fields::seed, std::bit_cast<std::int64_t>(seed_and_biome.little64()));
  reader.Field(&Fields::spawn_biome_type, seed_and_biome.little16());
  reader.Field(&Fields::custom_biome_name, cursor.readString());
  reader.Field(&Fields::dimension, cursor.signed32());
  reader.Field(&Fields::generator, cursor.signed32());
  reader.Field(&Fields::world_game_mode, cursor.signed32());
  reader.Field(&Fields::hardcore, cursor.boolean());
  reader.Field(&Fields::difficulty, cursor.signed32());
  reader.Field(&Fields::spawn_x, cursor.signed32());
  const auto spawn_y = cursor.var32();
  reader.Field(&Fields::spawn_y, protocol <= 924 ? (spawn_y << 1) ^ (0U - (spawn_y >> 31)) : spawn_y);
  reader.Field(&Fields::spawn_z, cursor.signed32());
  reader.Field(&Fields::achievements_disabled, cursor.boolean());
  reader.Field(&Fields::editor_world_type, cursor.signed32());
  reader.Field(&Fields::created_in_editor, cursor.boolean());
  reader.Field(&Fields::exported_from_editor, cursor.boolean());
  const auto migration_offset = cursor.offset();
  if (protocol == 2225) reader.Field(&Fields::editor_migration, cursor.byte());
  if (!reader.Migration(migration_offset, cursor.offset())) return Status::CapacityExceeded;
  reader.Field(&Fields::day_cycle_lock_time, cursor.signed32());
  reader.Field(&Fields::education_offer, cursor.signed32());
  reader.Field(&Fields::education_features_enabled, cursor.boolean());
  reader.Field(&Fields::education_product_id, cursor.readString());
  reader.Field(&Fields::rain_level, cursor.finiteFloat());
  reader.Field(&Fields::lightning_level, cursor.finiteFloat());
  reader.Field(&Fields::confirmed_platform_locked_content, cursor.boolean());
  reader.Field(&Fields::multiplayer_game, cursor.boolean());
  reader.Field(&Fields::lan_broadcast, cursor.boolean());
  reader.Field(&Fields::xbl_broadcast_mode, cursor.signed32());
  reader.Field(&Fields::platform_broadcast_mode, cursor.signed32());
  reader.Field(&Fields::commands_enabled, cursor.boolean());
  reader.Field(&Fields::texture_pack_required, cursor.boolean());
  const auto rule_count = cursor.count(cursor.var32(), 3);
  for (std::uint32_t index = 0; index < rule_count && cursor.valid(); ++index) {
    const auto name = cursor.readString();
    const auto editable = cursor.boolean();
    decltype(StartGameRule::value) value;
    switch (cursor.var32()) {
      case 0:
        if (!Reader::allows_nil_rule) return Status::InvalidCanonicalBody;
        break;
      case 1:
        value = cursor.boolean();
        break;
      case 2: {
        const auto offset = cursor.offset();
        const auto bits = protocol <= 1001 ? cursor.var32() : cursor.little32();
        if (!reader.IntegerRule(offset, cursor.offset(), bits)) return Status::CapacityExceeded;
        value = std::bit_cast<std::int32_t>(bits);
        break;
      }
      case 3:
        value = cursor.finiteFloat();
        break;
      default:
        return Status::InvalidCanonicalBody;
    }
    if (cursor.valid()) reader.Rule(name, editable, std::move(value));
  }

  auto experiment_count = cursor.count(cursor.little32(), 2);
  for (std::uint32_t index = 0; index < experiment_count && cursor.valid(); ++index) {
    auto name = cursor.readString();
    auto enabled = cursor.boolean();
    if (cursor.valid()) reader.Experiment(name, enabled);
  }
  reader.Field(&Fields::experiments_previously_toggled, cursor.boolean());
  reader.Field(&Fields::bonus_chest, cursor.boolean());
  reader.Field(&Fields::start_with_map, cursor.boolean());
  const auto permission_offset = cursor.offset();
  const int raw_permission = protocol <= 1001 ? cursor.signed32() : cursor.byte();
  if (protocol <= 1001 && (raw_permission < 0 || raw_permission > 3)) return Status::InvalidCanonicalBody;
  const auto permission = static_cast<std::uint8_t>(raw_permission);
  reader.Field(&Fields::player_permissions, permission);
  if (!reader.Permission(permission_offset, cursor.offset(), permission)) return Status::CapacityExceeded;
  StartGameCursor tick_radius(cursor.readBytes(4));
  reader.Field(&Fields::server_chunk_tick_radius, std::bit_cast<std::int32_t>(tick_radius.little32()));
  reader.Field(&Fields::locked_behavior_pack, cursor.boolean());
  reader.Field(&Fields::locked_resource_pack, cursor.boolean());
  reader.Field(&Fields::from_locked_world_template, cursor.boolean());
  reader.Field(&Fields::use_msa_gamer_tags_only, cursor.boolean());
  reader.Field(&Fields::from_world_template, cursor.boolean());
  reader.Field(&Fields::world_template_option_locked, cursor.boolean());
  reader.Field(&Fields::only_spawn_v1_villagers, cursor.boolean());
  reader.Field(&Fields::persona_disabled, cursor.boolean());
  reader.Field(&Fields::custom_skins_disabled, cursor.boolean());
  reader.Field(&Fields::emote_chat_muted, cursor.boolean());
  reader.Field(&Fields::base_game_version, cursor.readString());
  StartGameCursor limited_size(cursor.readBytes(8));
  reader.Field(&Fields::limited_world_width, std::bit_cast<std::int32_t>(limited_size.little32()));
  reader.Field(&Fields::limited_world_length, std::bit_cast<std::int32_t>(limited_size.little32()));
  reader.Field(&Fields::new_nether, cursor.boolean());
  reader.Field(&Fields::education_uri_button_name, cursor.readString());
  reader.Field(&Fields::education_uri_link, cursor.readString());
  if (protocol == 898) {
    // The single legacy flag has no presence byte. False is the vanilla
    // default and must stay absent on hosts using the optional encoding.
    if (cursor.boolean()) reader.Field(&Fields::force_experimental_gameplay, true);
  } else if (cursor.boolean()) reader.Field(&Fields::force_experimental_gameplay, cursor.boolean());
  reader.Field(&Fields::chat_restriction, cursor.byte());
  reader.Field(&Fields::disable_player_interactions, cursor.boolean());
  if (protocol == 819 || protocol == 898) {
    reader.Field(&Fields::server_id, cursor.readString());
    reader.Field(&Fields::world_id, cursor.readString());
    reader.Field(&Fields::scenario_id, cursor.readString());
    reader.Field(&Fields::owner_id, cursor.readString());
  } else if (protocol >= 1001) {
    reader.Field(&Fields::server_editor_connection_policy, cursor.signed32());
    reader.Field(&Fields::allow_anonymous_block_drops_in_editor_worlds, cursor.boolean());
  }
  reader.Field(&Fields::level_id, cursor.readString());
  reader.Field(&Fields::world_name, cursor.readString());
  reader.Field(&Fields::template_content_identity, cursor.readString());
  reader.Field(&Fields::trial, cursor.boolean());
  reader.Field(&Fields::rewind_history_size, cursor.signed32());
  reader.Field(&Fields::server_authoritative_block_breaking, cursor.boolean());
  StartGameCursor world_time(cursor.readBytes(8));
  reader.Field(&Fields::time, std::bit_cast<std::int64_t>(world_time.little64()));
  reader.Field(&Fields::enchantment_seed, cursor.signed32());
  const auto blocks_offset = cursor.offset();
  const auto block_count = cursor.count(cursor.var32(), 4);
  for (std::uint32_t index = 0; index < block_count && cursor.valid(); ++index) {
    const auto name = cursor.readString();
    if (!reader.BlockDefinition(cursor, name)) return Status::InvalidCanonicalBody;
  }
  if (!reader.BlockList(blocks_offset, cursor.offset(), block_count)) return Status::CapacityExceeded;
  reader.Field(&Fields::multiplayer_correlation_id, cursor.readString());
  reader.Field(&Fields::server_authoritative_inventory, cursor.boolean());
  reader.Field(&Fields::game_version, cursor.readString());
  if (!reader.PlayerProperties(cursor)) return Status::InvalidCanonicalBody;
  const auto checksum_offset = cursor.offset();
  reader.Field(&Fields::checksum, cursor.little64());
  if (!reader.Checksum(checksum_offset, cursor.offset())) return Status::CapacityExceeded;
  reader.Field(&Fields::template_id, ReadStartGameUuid(cursor));
  const auto generation_offset = cursor.offset();
  reader.Field(&Fields::client_generation, cursor.boolean());
  reader.Field(&Fields::hashes, cursor.boolean());
  reader.Field(&Fields::authoritative_sound, cursor.boolean());
  if (protocol == 1001 && cursor.boolean()) return Status::UnsupportedWorld;
  if (!reader.GenerationAndLogging(generation_offset, cursor))
    return Status::CapacityExceeded;
  if (protocol >= 924) reader.JoinInformation(cursor);
  return cursor.valid() ? Status::Converted : Status::InvalidCanonicalBody;
}

template <class Reader>
[[nodiscard]] inline StartGameConversionStatus Visit2225StartGameThroughJoin(
    StartGameCursor& cursor, Reader& reader) {
  return VisitHostStartGameThroughJoin(2225, cursor, reader);
}

template <class Reader>
[[nodiscard]] inline bool VisitComplete2225StartGameTelemetry(
    StartGameCursor& cursor, Reader& reader) {
  reader.Field(&StartGameSnapshot::server_id, cursor.readString());
  reader.Field(&StartGameSnapshot::scenario_id, cursor.readString());
  reader.Field(&StartGameSnapshot::world_id, cursor.readString());
  reader.Field(&StartGameSnapshot::owner_id, cursor.readString());
  return cursor.finished();
}

[[nodiscard]] inline bool Read2225StartGameThroughJoin(
    StartGameCursor& cursor, std::string_view body, StartGameSnapshot& snapshot) {
  P2225StartGameSnapshotReader reader{snapshot, body};
  return Visit2225StartGameThroughJoin(cursor, reader) == StartGameConversionStatus::Converted;
}

[[nodiscard]] inline bool ReadCompleteStartGameTelemetry(
    StartGameCursor& cursor, StartGameSnapshot& snapshot) {
  P2225StartGameSnapshotReader reader{snapshot, {}};
  return VisitComplete2225StartGameTelemetry(cursor, reader);
}

[[nodiscard]] inline StartGameConversionStatus Decode2225StartGame(
    std::string_view body, StartGameSnapshot& output) {
  if (body.size() > kStartGameBodyBudget) {
    return StartGameConversionStatus::CapacityExceeded;
  }
  StartGameSnapshot snapshot;
  StartGameCursor cursor(body);
  if (!Read2225StartGameThroughJoin(cursor, body, snapshot) ||
      !ReadCompleteStartGameTelemetry(cursor, snapshot) || snapshot.chat_restriction > 2)
    return StartGameConversionStatus::InvalidCanonicalBody;
  output = std::move(snapshot);
  return StartGameConversionStatus::Converted;
}

}  // namespace magicstar::packet_adapters::detail

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_START_GAME_READER_H_
