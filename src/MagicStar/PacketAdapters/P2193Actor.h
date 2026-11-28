#ifndef MAGICSTAR_PACKET_ADAPTERS_P2193_ACTOR_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2193_ACTOR_H_

#include <algorithm>
#include <array>
#include <bit>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2193BlockProjection.h"
#include "MagicStar/PacketAdapters/P2193Item.h"
#include "MagicStar/PacketAdapters/P2225Actor.h"

namespace magicstar::packet_adapters {

namespace detail {

// Sorted vanilla identifiers from the pinned 2193 native packet 119.
inline constexpr std::array<std::string_view, 137> kP2193ActorTypes{
    "minecraft:agent",
    "minecraft:allay",
    "minecraft:area_effect_cloud",
    "minecraft:armadillo",
    "minecraft:armor_stand",
    "minecraft:arrow",
    "minecraft:axolotl",
    "minecraft:balloon",
    "minecraft:bat",
    "minecraft:bee",
    "minecraft:blaze",
    "minecraft:boat",
    "minecraft:bogged",
    "minecraft:breeze",
    "minecraft:breeze_wind_charge_projectile",
    "minecraft:camel",
    "minecraft:camel_husk",
    "minecraft:cat",
    "minecraft:cave_spider",
    "minecraft:chest_boat",
    "minecraft:chest_minecart",
    "minecraft:chicken",
    "minecraft:cod",
    "minecraft:command_block_minecart",
    "minecraft:copper_golem",
    "minecraft:cow",
    "minecraft:creaking",
    "minecraft:creeper",
    "minecraft:cushion",
    "minecraft:dolphin",
    "minecraft:donkey",
    "minecraft:dragon_fireball",
    "minecraft:drowned",
    "minecraft:egg",
    "minecraft:elder_guardian",
    "minecraft:elder_guardian_ghost",
    "minecraft:ender_crystal",
    "minecraft:ender_dragon",
    "minecraft:ender_pearl",
    "minecraft:enderman",
    "minecraft:endermite",
    "minecraft:evocation_fang",
    "minecraft:evocation_illager",
    "minecraft:eye_of_ender_signal",
    "minecraft:falling_block",
    "minecraft:fireball",
    "minecraft:fireworks_rocket",
    "minecraft:fishing_hook",
    "minecraft:fox",
    "minecraft:frog",
    "minecraft:ghast",
    "minecraft:glow_squid",
    "minecraft:goat",
    "minecraft:guardian",
    "minecraft:happy_ghast",
    "minecraft:hoglin",
    "minecraft:hopper_minecart",
    "minecraft:horse",
    "minecraft:husk",
    "minecraft:ice_bomb",
    "minecraft:iron_golem",
    "minecraft:item",
    "minecraft:leash_knot",
    "minecraft:lightning_bolt",
    "minecraft:lingering_potion",
    "minecraft:llama",
    "minecraft:llama_spit",
    "minecraft:magma_cube",
    "minecraft:minecart",
    "minecraft:mooshroom",
    "minecraft:mule",
    "minecraft:nautilus",
    "minecraft:npc",
    "minecraft:ocelot",
    "minecraft:ominous_item_spawner",
    "minecraft:painting",
    "minecraft:panda",
    "minecraft:parched",
    "minecraft:parrot",
    "minecraft:phantom",
    "minecraft:pig",
    "minecraft:piglin",
    "minecraft:piglin_brute",
    "minecraft:pillager",
    "minecraft:player",
    "minecraft:polar_bear",
    "minecraft:pufferfish",
    "minecraft:rabbit",
    "minecraft:ravager",
    "minecraft:salmon",
    "minecraft:sheep",
    "minecraft:shulker",
    "minecraft:shulker_bullet",
    "minecraft:silverfish",
    "minecraft:skeleton",
    "minecraft:skeleton_horse",
    "minecraft:slime",
    "minecraft:small_fireball",
    "minecraft:sniffer",
    "minecraft:snow_golem",
    "minecraft:snowball",
    "minecraft:spider",
    "minecraft:splash_potion",
    "minecraft:squid",
    "minecraft:stray",
    "minecraft:strider",
    "minecraft:sulfur_cube",
    "minecraft:tadpole",
    "minecraft:thrown_trident",
    "minecraft:tnt",
    "minecraft:tnt_minecart",
    "minecraft:trader_llama",
    "minecraft:tripod_camera",
    "minecraft:tropicalfish",
    "minecraft:turtle",
    "minecraft:vex",
    "minecraft:villager",
    "minecraft:villager_v2",
    "minecraft:vindicator",
    "minecraft:wandering_trader",
    "minecraft:warden",
    "minecraft:wind_charge_projectile",
    "minecraft:witch",
    "minecraft:wither",
    "minecraft:wither_skeleton",
    "minecraft:wither_skull",
    "minecraft:wither_skull_dangerous",
    "minecraft:wolf",
    "minecraft:xp_bottle",
    "minecraft:xp_orb",
    "minecraft:zoglin",
    "minecraft:zombie",
    "minecraft:zombie_horse",
    "minecraft:zombie_nautilus",
    "minecraft:zombie_pigman",
    "minecraft:zombie_villager",
    "minecraft:zombie_villager_v2",
};

inline P2225ActorDataConversionStatus WriteP2193ActorEnvelope(
    std::string_view body, const P2225ActorEnvelope& view, std::string& output,
    const P2193ItemBinding* binding = nullptr) {
  using Status = P2225ActorDataConversionStatus;
  if (view.passenger_present) return Status::Unsupported;
  std::string converted;
  auto append = [&](std::string_view bytes) {
    if (bytes.size() > kP2225ActorDataBodyBudget - converted.size())
      return false;
    converted.append(bytes);
    return true;
  };
  std::size_t copied = 0;
  if (view.item_end != 0) {
    if (!binding) return Status::Unsupported;
    auto item = WriteP2193ItemInstanceNew(view.item, *binding);
    if (!item) return Status::Unsupported;
    if (!append(body.substr(0, view.item_offset)) || !append(*item)) return Status::TooLarge;
    copied = view.item_end;
  }
  for (const auto& entry : view.metadata) {
    const bool has_display_tile = entry.key == 16 && entry.type == 2 && entry.integer != 0;
    // Other actor types can use key 16 for values unrelated to block IDs.
    if (entry.key > 143 || (has_display_tile && CanonicalP2225DisplayMinecartType(view.actor_type).empty()))
      return Status::Unsupported;
    if (!has_display_tile && (entry.key != 23 || entry.type != 2)) continue;
    const auto source = std::bit_cast<std::uint32_t>(entry.integer);
    auto mapped = ProjectP2225BlockNetworkIdToP2193(source);
    if (!mapped) return Status::Unsupported;
    if (!append(body.substr(copied, entry.value_offset - copied)))
      return Status::TooLarge;
    std::string encoded;
    const auto bits = *mapped;
    wire::appendVarUInt32(encoded, (bits << 1) ^ (0U - (bits >> 31)));
    if (!append(encoded)) return Status::TooLarge;
    copied = entry.end;
  }
  if (view.passenger_end != 0) {
    if (!append(body.substr(copied, view.passenger_offset - copied)))
      return Status::TooLarge;
    copied = view.passenger_end;
  }
  if (!append(body.substr(copied))) return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}

}  // namespace detail

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2225AddPlayerToP2193(
    std::string_view body, std::string& output, const P2193ItemBinding& binding) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
  detail::P2225ActorEnvelope view;
  const auto status = detail::ReadP2225AddPlayer(body, view);
  if (status != Status::Converted) return status;
  return detail::WriteP2193ActorEnvelope(body, view, output, &binding);
}

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2225AddItemActorToP2193(
    std::string_view body, std::string& output, const P2193ItemBinding& binding) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
  detail::P2225ActorEnvelope view;
  const auto status = detail::ReadP2225AddItemActor(body, view);
  if (status != Status::Converted) return status;
  return detail::WriteP2193ActorEnvelope(body, view, output, &binding);
}

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2225AddActorToP2193(
    std::string_view body, std::string& output) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
  detail::P2225ActorEnvelope view;
  auto status = detail::ReadP2225AddActor(body, view);
  if (status != Status::Converted) return status;
  if (!std::binary_search(detail::kP2193ActorTypes.begin(),
                          detail::kP2193ActorTypes.end(), view.actor_type))
    return Status::Unsupported;
  return detail::WriteP2193ActorEnvelope(body, view, output);
}

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2225ActorDataToP2193(
    std::string_view body, std::string& output,
    const P2225MinecartDisplayActor* minecart = nullptr) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
  detail::P2225ActorEnvelope view;
  auto status = detail::ReadP2225ActorData(body, view, minecart);
  if (status != Status::Converted) return status;
  return detail::WriteP2193ActorEnvelope(body, view, output);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2193_ACTOR_H_
