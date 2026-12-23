#pragma once

#include <algorithm>
#include <bit>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P2225/P2225StartGameReader.h"

namespace magicstar::packet_adapters {

struct P120Pre671StartGameBody {
    std::string body;
    std::string embeddedItems;
    std::uint64_t nativeRuntimeId = 0;
    bool publishedBlockIdsAreHashes = true;
};

namespace detail {

inline bool WriteP120Pre671StartGameRules(StartGameWriter& writer, const std::vector<StartGameRule>& rules) {
    writer.varUInt32(static_cast<std::uint32_t>(rules.size()));
    for (const auto& rule : rules) {
        writer.string(rule.name);
        writer.boolean(rule.editable);
        if (const auto* value = std::get_if<bool>(&rule.value)) {
            writer.varUInt32(1);
            writer.boolean(*value);
        } else if (const auto* value = std::get_if<std::int32_t>(&rule.value)) {
            writer.varUInt32(2);
            writer.varUInt32(std::bit_cast<std::uint32_t>(*value));
        } else if (const auto* value = std::get_if<float>(&rule.value)) {
            writer.varUInt32(3);
            writer.float32(*value);
        } else {
            return false; // Neither verified older layout has an unset rule type.
        }
    }
    return true;
}

// Only named, independently verified pre-671 protocol profiles should
// instantiate this layout. The exact target base version and table belong
// to the selected profile, never to a client-supplied value.
enum class P120EditorWorldField : std::uint8_t { Boolean, WorldType };

template <class Profile, bool TargetBlockIdsAreHashes = true,
          P120EditorWorldField EditorWorld = P120EditorWorldField::WorldType>
[[nodiscard]] inline StartGameConversionStatus ProjectP2225Pre671StartGame(
    std::string_view nativeBody, P120Pre671StartGameBody& output, P2225DefinitionSha256 sha256) {
    using Status = StartGameConversionStatus;
    StartGameSnapshot world;
    const auto status = Decode2225StartGame(nativeBody, world);
    if (status != Status::Converted) return status;
    if (!world.hashes) return Status::UnsupportedPalette;

    // Match the optional empty pack exchange. Neither active Hardcore nor
    // unsupported world formats can be represented as an ordinary vanilla world.
    if (world.base_game_version != "*" || world.hardcore || world.client_generation ||
        world.entity_unique_id == 0 || world.entity_runtime_id == 0 ||
        world.dimension != 0 || world.spawn_biome_type != 0 ||
        world.player_game_mode < 0 || world.player_game_mode > 2 ||
        world.world_game_mode < 0 || world.world_game_mode > 2 ||
        (world.achievements_disabled && (world.player_game_mode == 1 || world.world_game_mode == 1)) ||
        world.difficulty < 0 || world.difficulty > 3 || world.player_permissions > 3 ||
        world.rewind_history_size < 0 || world.editor_world_type != 0 ||
        world.created_in_editor || world.exported_from_editor || world.editor_migration != 0 ||
        world.server_editor_connection_policy != 0 || world.allow_anonymous_block_drops_in_editor_worlds ||
        world.education_offer != 0 || world.education_features_enabled || !world.education_product_id.empty() ||
        !world.education_uri_button_name.empty() || !world.education_uri_link.empty() ||
        world.texture_pack_required || world.locked_behavior_pack || world.locked_resource_pack ||
        world.from_locked_world_template || world.from_world_template || world.world_template_option_locked ||
        (!world.template_content_identity.empty() &&
         world.template_content_identity != "00000000-0000-0000-0000-000000000000") ||
        world.template_id != StartGameUuid{} ||
        !world.experiments.empty() || world.experiments_previously_toggled ||
        world.force_experimental_gameplay.value_or(false) || world.trial || world.join ||
        world.player_property_nbt != std::string_view("\x0a\0\0", 3)) {
        return Status::UnsupportedWorld;
    }

    // An observed 26.60 vanilla profile includes 98 modern-only definitions.
    // Only this exact profile (or genuinely absent definitions) can omit them.
    if (!world.block_properties.empty()) {
        const auto digest = P2225VanillaDefinitionDigest(world.block_properties, sha256);
        if (!digest || *digest != "1e7e585257e8f57e4bf29f8c84f8b43683b007772ace91355302f0a22897d247") {
            return Status::UnsupportedWorld;
        }
    }

    P120Pre671StartGameBody result;
    result.embeddedItems = Profile::buildEmbeddedItems();
    if (result.embeddedItems.empty()) return Status::UnsupportedWorld;
    result.nativeRuntimeId = world.entity_runtime_id;
    result.publishedBlockIdsAreHashes = TargetBlockIdsAreHashes;
    StartGameWriter w;
    w.bytes.reserve(std::min(kStartGameBodyBudget, nativeBody.size() + result.embeddedItems.size()));
    w.varSigned64(world.entity_unique_id);
    w.varUInt64(world.entity_runtime_id);
    w.varSigned32(world.player_game_mode);
    for (const auto coordinate : world.position) w.float32(coordinate);
    w.float32(world.pitch);
    w.float32(world.yaw);
    w.littleSigned64(world.seed);
    w.little16(world.spawn_biome_type);
    w.string(world.custom_biome_name);
    w.varSigned32(world.dimension);
    w.varSigned32(world.generator);
    w.varSigned32(world.world_game_mode);
    w.varSigned32(world.difficulty); // Neither verified older layout has a Hardcore byte.
    w.varSigned32(world.spawn_x);
    const auto y = (world.spawn_y >> 1U) ^ (0U - (world.spawn_y & 1U));
    w.varUInt32(y); // 2225 signed-Y bits -> old unsigned-Y wire bits.
    w.varSigned32(world.spawn_z);
    w.boolean(world.achievements_disabled);
    if constexpr (EditorWorld == P120EditorWorldField::Boolean) {
        w.boolean(false); // An active editor world was refused before writing anything.
    } else {
        w.varSigned32(world.editor_world_type);
    }
    w.boolean(world.created_in_editor);
    w.boolean(world.exported_from_editor);
    w.varSigned32(world.day_cycle_lock_time);
    w.varSigned32(world.education_offer);
    w.boolean(world.education_features_enabled);
    w.string(world.education_product_id);
    w.float32(world.rain_level);
    w.float32(world.lightning_level);
    w.boolean(world.confirmed_platform_locked_content);
    w.boolean(world.multiplayer_game);
    w.boolean(world.lan_broadcast);
    w.varSigned32(world.xbl_broadcast_mode);
    w.varSigned32(world.platform_broadcast_mode);
    w.boolean(world.commands_enabled);
    w.boolean(world.texture_pack_required);
    if (!WriteP120Pre671StartGameRules(w, world.game_rules)) return Status::UnsupportedWorld;
    w.little32(0); // experiments
    w.boolean(world.experiments_previously_toggled);
    w.boolean(world.bonus_chest);
    w.boolean(world.start_with_map);
    w.varSigned32(world.player_permissions);
    w.littleSigned32(world.server_chunk_tick_radius);
    for (const auto flag : {world.locked_behavior_pack, world.locked_resource_pack,
             world.from_locked_world_template, world.use_msa_gamer_tags_only,
             world.from_world_template, world.world_template_option_locked, world.only_spawn_v1_villagers,
             world.persona_disabled, world.custom_skins_disabled, world.emote_chat_muted}) {
        w.boolean(flag);
    }
    w.string(Profile::baseGameVersion);
    w.littleSigned32(world.limited_world_width);
    w.littleSigned32(world.limited_world_length);
    w.boolean(world.new_nether);
    w.string(world.education_uri_button_name);
    w.string(world.education_uri_link);
    w.optionalBoolean(world.force_experimental_gameplay);
    w.byte(world.chat_restriction);
    w.boolean(world.disable_player_interactions);
    w.string(world.level_id);
    w.string(world.world_name);
    w.string(world.template_content_identity);
    w.boolean(world.trial);
    w.varSigned32(2); // Old wire explicitly announces server-authoritative rewind.
    w.varSigned32(world.rewind_history_size);
    w.boolean(world.server_authoritative_block_breaking);
    w.littleSigned64(world.time);
    w.varSigned32(world.enchantment_seed);
    w.varUInt32(0); // No client-specific block definitions in this projection.
    w.bytes.append(result.embeddedItems);
    w.string(world.multiplayer_correlation_id);
    w.boolean(world.server_authoritative_inventory);
    w.string(world.game_version); // Truthful server software/version, not the target's base version.
    w.bytes.append(world.player_property_nbt);
    w.little64(0); // The documented no-checksum value, not a fabricated registry hash.
    w.uuid(world.template_id);
    w.boolean(world.client_generation); // Already verified false on the genuine BDS world.
    // The native world was checked above and still uses hashes. This field
    // selects only the target's wire dictionary; the caller must bind it to
    // every outbound block-bearing packet on that same generation.
    w.boolean(result.publishedBlockIdsAreHashes);
    w.boolean(world.authoritative_sound);
    if (w.bytes.size() > kStartGameBodyBudget) return Status::CapacityExceeded;
    result.body = std::move(w.bytes);
    output = std::move(result);
    return Status::Converted;
}

} // namespace detail
} // namespace magicstar::packet_adapters
