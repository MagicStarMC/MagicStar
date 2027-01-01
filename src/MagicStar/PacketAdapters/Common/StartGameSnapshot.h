#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include "MagicStar/Common/VarUInt.h"
#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters::detail {

using StartGameUuid = std::array<char, 16>;

struct StartGameRule {
  std::string name;
  bool editable = false;
  std::variant<std::monostate, bool, std::int32_t, float> value;
};

struct StartGameExperiment {
  std::string name;
  bool enabled = false;
};

struct StartGameBlockDefinition {
  std::string name;
  std::string network_nbt;
};

struct StartGameGathering {
  StartGameUuid experience_id{};
  std::string experience_name;
  std::optional<StartGameUuid> experience_world_id;
  std::optional<std::string> experience_world_name;
  std::string creator_id;
  std::optional<StartGameUuid> target_id;
  std::optional<std::string> scenario_id;
  std::optional<std::string> server_id;
};

struct StartGameStoreEntryPoint {
  std::string store_id;
  std::string store_category;
};

struct StartGamePresence {
  std::optional<std::string> rich_id;
};

struct StartGameJoinInformation {
  std::optional<StartGameGathering> gathering;
  std::optional<StartGameStoreEntryPoint> store;
  std::optional<StartGamePresence> presence;
};

struct StartGameSnapshot {
  std::int64_t entity_unique_id{};
  std::uint64_t entity_runtime_id{};
  std::int32_t player_game_mode{};
  std::array<float, 3> position{};
  float pitch{};
  float yaw{};
  std::int64_t seed{};
  std::uint16_t spawn_biome_type{};
  std::string custom_biome_name{};
  std::int32_t dimension{};
  std::int32_t generator{};
  std::int32_t world_game_mode{};
  bool hardcore{};
  std::int32_t difficulty{};
  std::int32_t spawn_x{};
  std::uint32_t spawn_y{};
  std::int32_t spawn_z{};
  bool achievements_disabled{};
  std::int32_t editor_world_type{};
  bool created_in_editor{};
  bool exported_from_editor{};
  std::uint8_t editor_migration = 0;
  std::int32_t day_cycle_lock_time{};
  std::int32_t education_offer{};
  bool education_features_enabled{};
  std::string education_product_id{};
  float rain_level{};
  float lightning_level{};
  bool confirmed_platform_locked_content{};
  bool multiplayer_game{};
  bool lan_broadcast{};
  std::int32_t xbl_broadcast_mode{};
  std::int32_t platform_broadcast_mode{};
  bool commands_enabled{};
  bool texture_pack_required{};
  std::vector<StartGameRule> game_rules;
  std::vector<StartGameExperiment> experiments;
  bool experiments_previously_toggled{};
  bool bonus_chest{};
  bool start_with_map{};
  std::uint8_t player_permissions{};
  std::int32_t server_chunk_tick_radius{};
  bool locked_behavior_pack{};
  bool locked_resource_pack{};
  bool from_locked_world_template{};
  bool use_msa_gamer_tags_only{};
  bool from_world_template{};
  bool world_template_option_locked{};
  bool only_spawn_v1_villagers{};
  bool persona_disabled{};
  bool custom_skins_disabled{};
  bool emote_chat_muted{};
  std::string base_game_version{};
  std::int32_t limited_world_width{};
  std::int32_t limited_world_length{};
  bool new_nether{};
  std::string education_uri_button_name{};
  std::string education_uri_link{};
  std::optional<bool> force_experimental_gameplay{};
  std::uint8_t chat_restriction{};
  bool disable_player_interactions{};
  std::int32_t server_editor_connection_policy{};
  bool allow_anonymous_block_drops_in_editor_worlds{};
  std::string level_id{};
  std::string world_name{};
  std::string template_content_identity{};
  bool trial{};
  std::int32_t rewind_history_size{};
  bool server_authoritative_block_breaking{};
  std::int64_t time{};
  std::int32_t enchantment_seed{};
  std::vector<StartGameBlockDefinition> block_properties;
  std::string multiplayer_correlation_id{};
  bool server_authoritative_inventory{};
  std::string game_version{};
  std::string player_property_nbt{};
  std::uint64_t checksum{};
  StartGameUuid template_id{};
  bool client_generation{};
  bool hashes{};
  bool authoritative_sound{};
  std::optional<StartGameJoinInformation> join;
  std::string server_id{};
  std::string scenario_id{};
  std::string world_id{};
  std::string owner_id{};
};

struct StartGameTargetWorld {
  std::span<const StartGameBlockDefinition> block_properties;
  std::uint64_t checksum;
  bool client_generation;
};

class StartGameWriter {
public:
  void byte(std::uint8_t value) { bytes.push_back(static_cast<char>(value)); }
  void boolean(bool value) { byte(static_cast<std::uint8_t>(value)); }

  void varUInt32(std::uint32_t value) { wire::appendVarUInt32(bytes, value); }
  void varUInt64(std::uint64_t value) { binary::appendVarUInt(bytes, value); }

  void varSigned32(std::int32_t value) { varUInt32(zigzag(value)); }
  void varSigned64(std::int64_t value) { varUInt64(zigzag(value)); }

  void little16(std::uint16_t value) { little(value); }
  void little32(std::uint32_t value) { little(value); }
  void little64(std::uint64_t value) { little(value); }
  void littleSigned32(std::int32_t value) { little32(std::bit_cast<std::uint32_t>(value)); }
  void littleSigned64(std::int64_t value) { little64(std::bit_cast<std::uint64_t>(value)); }
  void float32(float value) { little32(std::bit_cast<std::uint32_t>(value)); }

  void string(std::string_view value) {
    varUInt32(static_cast<std::uint32_t>(value.size()));
    bytes.append(value);
  }

  void uuid(const StartGameUuid& value) { bytes.append(value.data(), value.size()); }

  void optionalBoolean(const std::optional<bool>& value) {
    boolean(value.has_value());
    if (value) boolean(*value);
  }

  void optionalString(const std::optional<std::string>& value) {
    boolean(value.has_value());
    if (value) string(*value);
  }

  void optionalUuid(const std::optional<StartGameUuid>& value) {
    boolean(value.has_value());
    if (value) uuid(*value);
  }

  std::string bytes;

private:
  template <typename Int>
  static std::make_unsigned_t<Int> zigzag(Int value) {
    using UInt = std::make_unsigned_t<Int>;
    auto bits = std::bit_cast<UInt>(value);
    return (bits << 1) ^ (UInt{0} - (bits >> (sizeof(Int) * 8 - 1)));
  }

  template <typename UInt>
  void little(UInt value) {
    for (unsigned index = 0; index < sizeof(value); ++index)
      byte(static_cast<std::uint8_t>(value >> (index * 8)));
  }
};

inline void WriteStartGameBlockProperties(
    StartGameWriter& writer, std::span<const StartGameBlockDefinition> properties) {
  writer.varUInt32(static_cast<std::uint32_t>(properties.size()));
  for (const auto& definition : properties) {
    writer.string(definition.name);
    writer.bytes.append(definition.network_nbt);
  }
}

inline void WriteStartGameRules(StartGameWriter& writer, const std::vector<StartGameRule>& rules,
                                int protocol = 2193) {
  writer.varUInt32(static_cast<std::uint32_t>(rules.size()));
  for (const auto& rule : rules) {
    writer.string(rule.name);
    writer.boolean(rule.editable);
    writer.varUInt32(static_cast<std::uint32_t>(rule.value.index()));
    std::visit([&writer, protocol](auto value) {
      using Value = decltype(value);
      if constexpr (std::is_same_v<Value, bool>) {
        writer.boolean(value);
      } else if constexpr (std::is_same_v<Value, std::int32_t>) {
        if (protocol <= 1001) writer.varUInt32(std::bit_cast<std::uint32_t>(value));
        else writer.littleSigned32(value);
      } else if constexpr (std::is_same_v<Value, float>) {
        writer.float32(value);
      }
    }, rule.value);
  }
}

// The snapshot retains the source's zigzag-encoded spawn Y. Pre-944 clients
// expect the unsigned representation of the coordinate instead.
inline void WriteStartGameWorld(StartGameWriter& writer, const StartGameSnapshot& snapshot,
                                const StartGameTargetWorld& target, int protocol = 2193,
                                std::string_view embeddedItems = {}) {
  writer.varSigned64(snapshot.entity_unique_id);
  writer.varUInt64(snapshot.entity_runtime_id);
  writer.varSigned32(snapshot.player_game_mode);
  for (float coordinate : snapshot.position) writer.float32(coordinate);
  writer.float32(snapshot.pitch);
  writer.float32(snapshot.yaw);
  writer.littleSigned64(snapshot.seed);
  writer.little16(snapshot.spawn_biome_type);
  writer.string(snapshot.custom_biome_name);
  writer.varSigned32(snapshot.dimension);
  writer.varSigned32(snapshot.generator);
  writer.varSigned32(snapshot.world_game_mode);
  if (protocol >= 671) writer.boolean(snapshot.hardcore);
  writer.varSigned32(snapshot.difficulty);
  writer.varSigned32(snapshot.spawn_x);
  const auto y = snapshot.spawn_y;
  writer.varUInt32(protocol <= 924 ? ((y >> 1) ^ (0U - (y & 1))) : y);
  writer.varSigned32(snapshot.spawn_z);
  writer.boolean(snapshot.achievements_disabled);
  if (protocol < 618) writer.boolean(snapshot.editor_world_type != 0);
  else writer.varSigned32(snapshot.editor_world_type);
  writer.boolean(snapshot.created_in_editor);
  writer.boolean(snapshot.exported_from_editor);
  if (protocol >= 2225) writer.byte(snapshot.editor_migration);
  writer.varSigned32(snapshot.day_cycle_lock_time);
  writer.varSigned32(snapshot.education_offer);
  writer.boolean(snapshot.education_features_enabled);
  writer.string(snapshot.education_product_id);
  writer.float32(snapshot.rain_level);
  writer.float32(snapshot.lightning_level);
  writer.boolean(snapshot.confirmed_platform_locked_content);
  writer.boolean(snapshot.multiplayer_game);
  writer.boolean(snapshot.lan_broadcast);
  writer.varSigned32(snapshot.xbl_broadcast_mode);
  writer.varSigned32(snapshot.platform_broadcast_mode);
  writer.boolean(snapshot.commands_enabled);
  writer.boolean(snapshot.texture_pack_required);
  WriteStartGameRules(writer, snapshot.game_rules, protocol);
  writer.little32(static_cast<std::uint32_t>(snapshot.experiments.size()));
  for (const auto& experiment : snapshot.experiments) {
    writer.string(experiment.name);
    writer.boolean(experiment.enabled);
  }
  writer.boolean(snapshot.experiments_previously_toggled);
  writer.boolean(snapshot.bonus_chest);
  writer.boolean(snapshot.start_with_map);
  if (protocol <= 1001) writer.varSigned32(snapshot.player_permissions);
  else writer.byte(snapshot.player_permissions);
  writer.littleSigned32(snapshot.server_chunk_tick_radius);
  writer.boolean(snapshot.locked_behavior_pack);
  writer.boolean(snapshot.locked_resource_pack);
  writer.boolean(snapshot.from_locked_world_template);
  writer.boolean(snapshot.use_msa_gamer_tags_only);
  writer.boolean(snapshot.from_world_template);
  writer.boolean(snapshot.world_template_option_locked);
  writer.boolean(snapshot.only_spawn_v1_villagers);
  writer.boolean(snapshot.persona_disabled);
  writer.boolean(snapshot.custom_skins_disabled);
  writer.boolean(snapshot.emote_chat_muted);
  writer.string(snapshot.base_game_version);
  writer.littleSigned32(snapshot.limited_world_width);
  writer.littleSigned32(snapshot.limited_world_length);
  writer.boolean(snapshot.new_nether);
  writer.string(snapshot.education_uri_button_name);
  writer.string(snapshot.education_uri_link);
  if (protocol == 859 || protocol == 860 || protocol == 898)
    writer.boolean(snapshot.force_experimental_gameplay.value_or(false));
  else writer.optionalBoolean(snapshot.force_experimental_gameplay);
  writer.byte(snapshot.chat_restriction);
  writer.boolean(snapshot.disable_player_interactions);
  if (protocol >= 1001) {
    writer.varSigned32(snapshot.server_editor_connection_policy);
    writer.boolean(snapshot.allow_anonymous_block_drops_in_editor_worlds);
  } else if (protocol >= 685 && protocol <= 898) {
    writer.string(snapshot.server_id);
    writer.string(snapshot.world_id);
    writer.string(snapshot.scenario_id);
    if (protocol >= 818) writer.string(snapshot.owner_id);
  }
  writer.string(snapshot.level_id);
  writer.string(snapshot.world_name);
  writer.string(snapshot.template_content_identity);
  writer.boolean(snapshot.trial);
  if (protocol <= 800) writer.varSigned32(protocol <= 776 ? 1 : 2);
  writer.varSigned32(snapshot.rewind_history_size);
  writer.boolean(snapshot.server_authoritative_block_breaking);
  writer.littleSigned64(snapshot.time);
  writer.varSigned32(snapshot.enchantment_seed);
  WriteStartGameBlockProperties(writer, target.block_properties);
  if (protocol <= 766) writer.bytes.append(embeddedItems);
  writer.string(snapshot.multiplayer_correlation_id);
  writer.boolean(snapshot.server_authoritative_inventory);
  writer.string(snapshot.game_version);
  writer.bytes.append(snapshot.player_property_nbt);
  writer.little64(target.checksum);
  writer.uuid(snapshot.template_id);
  writer.boolean(target.client_generation);
  writer.boolean(snapshot.hashes);
  if (protocol >= 827 && protocol <= 860) writer.boolean(false);
  writer.boolean(snapshot.authoritative_sound);
  if (protocol == 1001) writer.boolean(false);
}

inline void WriteStartGameGatheringAndStore(StartGameWriter& writer,
                                             const StartGameJoinInformation& join) {
  writer.boolean(join.gathering.has_value());
  if (join.gathering) {
    const auto& gathering = *join.gathering;
    writer.uuid(gathering.experience_id);
    writer.string(gathering.experience_name);
    writer.optionalUuid(gathering.experience_world_id);
    writer.optionalString(gathering.experience_world_name);
    writer.string(gathering.creator_id);
    writer.optionalUuid(gathering.target_id);
    writer.optionalString(gathering.scenario_id);
    writer.optionalString(gathering.server_id);
  }
  writer.boolean(join.store.has_value());
  if (join.store) {
    writer.string(join.store->store_id);
    writer.string(join.store->store_category);
  }
}

inline void WriteStartGameIds(StartGameWriter& writer, const StartGameSnapshot& snapshot) {
  writer.string(snapshot.server_id);
  writer.string(snapshot.scenario_id);
  writer.string(snapshot.world_id);
  writer.string(snapshot.owner_id);
}

}  // namespace magicstar::packet_adapters::detail
