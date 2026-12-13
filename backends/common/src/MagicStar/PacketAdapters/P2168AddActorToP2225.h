#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2168ActorMetadata.h"
#include "MagicStar/PacketAdapters/P2225Actor.h"

namespace magicstar::packet_adapters {
namespace detail {

// Intersection of the native vanilla 2168 and 2225 packet 119 directories.
inline constexpr auto kP2168ToP2225ActorTypes = std::to_array<std::string_view>({
    "minecraft:agent", "minecraft:allay", "minecraft:area_effect_cloud", "minecraft:armadillo",
    "minecraft:armor_stand", "minecraft:arrow", "minecraft:axolotl", "minecraft:balloon",
    "minecraft:bat", "minecraft:bee", "minecraft:blaze", "minecraft:boat", "minecraft:bogged",
    "minecraft:breeze", "minecraft:breeze_wind_charge_projectile", "minecraft:camel",
    "minecraft:camel_husk", "minecraft:cat", "minecraft:cave_spider", "minecraft:chest_boat",
    "minecraft:chest_minecart", "minecraft:chicken", "minecraft:cod", "minecraft:command_block_minecart",
    "minecraft:copper_golem", "minecraft:cow", "minecraft:creaking", "minecraft:creeper",
    "minecraft:dolphin", "minecraft:donkey", "minecraft:dragon_fireball", "minecraft:drowned",
    "minecraft:egg", "minecraft:elder_guardian", "minecraft:elder_guardian_ghost",
    "minecraft:ender_crystal", "minecraft:ender_dragon", "minecraft:ender_pearl", "minecraft:enderman",
    "minecraft:endermite", "minecraft:evocation_fang", "minecraft:evocation_illager",
    "minecraft:eye_of_ender_signal", "minecraft:falling_block", "minecraft:fireball",
    "minecraft:fireworks_rocket", "minecraft:fishing_hook", "minecraft:fox", "minecraft:frog",
    "minecraft:ghast", "minecraft:glow_squid", "minecraft:goat", "minecraft:guardian",
    "minecraft:happy_ghast", "minecraft:hoglin", "minecraft:hopper_minecart", "minecraft:horse",
    "minecraft:husk", "minecraft:ice_bomb", "minecraft:iron_golem", "minecraft:item",
    "minecraft:leash_knot", "minecraft:lightning_bolt", "minecraft:lingering_potion", "minecraft:llama",
    "minecraft:llama_spit", "minecraft:magma_cube", "minecraft:minecart", "minecraft:mooshroom",
    "minecraft:mule", "minecraft:nautilus", "minecraft:npc", "minecraft:ocelot",
    "minecraft:ominous_item_spawner", "minecraft:painting", "minecraft:panda", "minecraft:parched",
    "minecraft:parrot", "minecraft:phantom", "minecraft:pig", "minecraft:piglin",
    "minecraft:piglin_brute", "minecraft:pillager", "minecraft:player", "minecraft:polar_bear",
    "minecraft:pufferfish", "minecraft:rabbit", "minecraft:ravager", "minecraft:salmon",
    "minecraft:sheep", "minecraft:shulker", "minecraft:shulker_bullet", "minecraft:silverfish",
    "minecraft:skeleton", "minecraft:skeleton_horse", "minecraft:slime", "minecraft:small_fireball",
    "minecraft:sniffer", "minecraft:snow_golem", "minecraft:snowball", "minecraft:spider",
    "minecraft:splash_potion", "minecraft:squid", "minecraft:stray", "minecraft:strider",
    "minecraft:sulfur_cube", "minecraft:tadpole", "minecraft:thrown_trident", "minecraft:tnt",
    "minecraft:tnt_minecart", "minecraft:trader_llama", "minecraft:tripod_camera",
    "minecraft:tropicalfish", "minecraft:turtle", "minecraft:vex", "minecraft:villager",
    "minecraft:villager_v2", "minecraft:vindicator", "minecraft:wandering_trader", "minecraft:warden",
    "minecraft:wind_charge_projectile", "minecraft:witch", "minecraft:wither",
    "minecraft:wither_skeleton", "minecraft:wither_skull", "minecraft:wither_skull_dangerous",
    "minecraft:wolf", "minecraft:xp_bottle", "minecraft:xp_orb", "minecraft:zoglin", "minecraft:zombie",
    "minecraft:zombie_horse", "minecraft:zombie_nautilus", "minecraft:zombie_pigman",
    "minecraft:zombie_villager", "minecraft:zombie_villager_v2",
});
static_assert(std::is_sorted(kP2168ToP2225ActorTypes.begin(), kP2168ToP2225ActorTypes.end()));

} // namespace detail

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2168AddActorToP2225(
    std::string_view body, std::string& output) {
    using Status = P2225ActorDataConversionStatus;
    if (body.size() >= kP2225ActorDataBodyBudget) return Status::TooLarge;

    detail::StartGameCursor cursor(body);
    const auto [type_offset, type_length] = detail::ReadP2225AddActorPrefix(cursor);
    if (!cursor.valid()) return Status::Malformed;
    const auto actor_type = body.substr(type_offset, type_length);
    if (!std::binary_search(detail::kP2168ToP2225ActorTypes.begin(), detail::kP2168ToP2225ActorTypes.end(), actor_type))
        return Status::Unsupported;
    const auto status = detail::ReadP2168ActorMetadataForP2225(cursor);
    if (status != Status::Converted) return status;
    detail::ReadP2225ActorProperties(cursor);
    detail::ReadP2225ActorLinks(cursor);
    if (!cursor.finished()) return Status::Malformed;

    std::string converted;
    converted.reserve(body.size() + 1);
    converted.append(body);
    converted.push_back('\0'); // The 2168 body has no PassengerOfBlock field.
    output.swap(converted);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
