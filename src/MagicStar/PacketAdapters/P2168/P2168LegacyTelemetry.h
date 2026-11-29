#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_LEGACY_TELEMETRY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_LEGACY_TELEMETRY_H_

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P1001/P1001StartGameAdapter.h"
#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P2168/P2168ItemBinding.h"

namespace magicstar::packet_adapters {

enum class P2168TelemetryStatus { Converted, Omitted, Malformed, TooLarge };

// The largest 2225 variant contains a 1000-byte command and 2048-byte error list.
inline constexpr std::size_t kP2168TelemetryBodyBudget = 4096;

namespace detail {

enum class TelemetryVariant : std::uint8_t {
  Achievement, Interaction, PortalCreated, PortalUsed, MobKilled, CauldronUsed,
  PlayerDied, BossKilled, SlashCommand, MobBorn, POICauldronUsed, ComposterUsed,
  BellUsed, ActorDefinition, RaidUpdate, TargetBlockHit, PiglinBarter,
  PlayerWaxedOrUnwaxedCopper, CodeBuilderRuntimeAction, CodeBuilderScoreboard,
  ItemUsed, Empty
};

// Event type and Event Data's variant ordinal are separate fields in both schemas.
inline constexpr std::array<TelemetryVariant, 32> kTelemetryVariantByType{
    TelemetryVariant::Achievement, TelemetryVariant::Interaction,
    TelemetryVariant::PortalCreated, TelemetryVariant::PortalUsed,
    TelemetryVariant::MobKilled, TelemetryVariant::CauldronUsed,
    TelemetryVariant::PlayerDied, TelemetryVariant::BossKilled,
    TelemetryVariant::Empty, TelemetryVariant::Empty, TelemetryVariant::Empty,
    TelemetryVariant::SlashCommand, TelemetryVariant::Empty, TelemetryVariant::MobBorn,
    TelemetryVariant::Empty, TelemetryVariant::POICauldronUsed,
    TelemetryVariant::ComposterUsed, TelemetryVariant::BellUsed,
    TelemetryVariant::ActorDefinition, TelemetryVariant::RaidUpdate,
    TelemetryVariant::Empty, TelemetryVariant::Empty, TelemetryVariant::Empty,
    TelemetryVariant::TargetBlockHit, TelemetryVariant::PiglinBarter,
    TelemetryVariant::PlayerWaxedOrUnwaxedCopper, TelemetryVariant::CodeBuilderRuntimeAction,
    TelemetryVariant::CodeBuilderScoreboard, TelemetryVariant::Empty,
    TelemetryVariant::Empty, TelemetryVariant::Empty, TelemetryVariant::ItemUsed};

[[nodiscard]] inline bool SharedTelemetryAchievement(std::uint8_t id) {
  // MinecraftEventing::AchievementIds is sparse before SelfPublishedAuthor (71).
  constexpr std::array<std::uint8_t, 16> early{
      7, 10, 20, 21, 29, 30, 37, 38, 39, 40, 50, 52, 53, 54, 56, 58};
  return (id >= 60 && id <= 69) || (id >= 71 && id <= 126) ||
         std::binary_search(early.begin(), early.end(), id);
}

[[nodiscard]] inline bool SharedTelemetryActorType(std::int32_t type) {
  // Intersection by name of the two published Mojang ActorType schemas. The
  // numeric values agree in both native SDKs; these are full type IDs with flags.
  constexpr std::array types{
      1, 64, 65, 66, 67, 69, 70, 71, 72, 77, 78, 83, 88, 90, 93, 95, 107, 117,
      119, 145, 154, 218, 256, 307, 312, 317, 318, 319, 378, 379, 383, 390, 768,
      788, 789, 886, 916, 921, 2816, 2849, 2853, 2854, 2857, 2858, 2859, 2861,
      2865, 2866, 2869, 2870, 2873, 2875, 2920, 2921, 2930, 2936, 2947, 2956,
      2962, 4864, 4874, 4875, 4876, 4877, 4880, 4882, 4892, 4893, 4938, 4977,
      4985, 4988, 4989, 4992, 4994, 4996, 5002, 5003, 5006, 5011, 5021, 8960,
      8977, 8991, 9068, 9069, 9071, 9072, 9089, 9093, 9109, 21248, 21262, 21270,
      21278, 21323, 33024, 33043, 68352, 68388, 68404, 68410, 68478, 70552, 74646,
      199424, 199456, 199468, 199471, 199534, 199540, 264960, 264995, 264999, 265000,
      265015, 524288, 524372, 524384, 524385, 524386, 524387, 524388, 1116928,
      1116962, 1116974, 1116976, 1117072, 1117079, 2118400, 2118423, 2118424,
      2118425, 2183962, 2183963, 4194304, 4194372, 4194380, 4194383, 4194385,
      4194386, 4194389, 4194390, 4194391, 4194393, 4194395, 4194398, 4194405,
      4194406, 4194407, 4194410, 4194445, 4194447, 8388608, 12582985, 12582992,
      16777984, 16777999, 16778099};
  return std::binary_search(types.begin(), types.end(), type);
}

[[nodiscard]] inline bool SourceOnlyTelemetryActorType(std::int32_t type) {
  return type == 199579 || type == 4194460;  // Frostbite and IceBall
}

template <typename TranslateItemId>
[[nodiscard]] inline P2168TelemetryStatus ProjectP2225LegacyTelemetry(
    std::string_view body, std::size_t command_limit,
    TranslateItemId translate_item_id, std::string& output) {
  using Status = P2168TelemetryStatus;
  using Variant = detail::TelemetryVariant;
  if (body.size() > kP2168TelemetryBodyBudget) return Status::TooLarge;
  detail::StartGameCursor cursor(body);
  cursor.var64();  // ZigZag64 ActorUniqueID, preserved verbatim.
  auto type = cursor.signed32();
  cursor.boolean();
  auto ordinal = cursor.var32();
  if (!cursor.valid() || type < 0 ||
      static_cast<std::size_t>(type) >= detail::kTelemetryVariantByType.size())
    return Status::Malformed;
  auto variant = detail::kTelemetryVariantByType[static_cast<std::size_t>(type)];
  if (static_cast<std::uint32_t>(variant) != ordinal) return Status::Malformed;

  auto readTextSize = [&cursor]() {
    auto size = cursor.var32();
    cursor.skip(size);
    return size;
  };
  struct ItemField {
    std::size_t begin;
    std::size_t end;
    std::int32_t id;
  };
  std::optional<ItemField> item;
  auto readItemId = [&]() {
    const auto begin = cursor.offset();
    auto low = static_cast<std::uint16_t>(cursor.byte());
    auto high = static_cast<std::uint16_t>(cursor.byte());
    const auto id = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(low | (high << 8)));
    item = ItemField{begin, cursor.offset(), id};
  };

  bool representable = true;
  std::size_t child_begin = 0;
  std::size_t child_end = 0;
  switch (variant) {
    case Variant::Achievement: {
      auto achievement = cursor.byte();
      if (achievement == 127) representable = false;
      else if (!detail::SharedTelemetryAchievement(achievement)) return Status::Malformed;
      break;
    }
    case Variant::Interaction: {
      cursor.var64();
      auto interaction = cursor.byte();
      if (interaction < 1 || interaction > 17) return Status::Malformed;
      representable = !detail::SourceOnlyTelemetryActorType(cursor.signed32());
      cursor.signed32();
      cursor.byte();
      break;
    }
    case Variant::PortalCreated:
    case Variant::TargetBlockHit:
      cursor.signed32();
      break;
    case Variant::PortalUsed:
      cursor.vars(2);
      break;
    case Variant::MobKilled: {
      cursor.var64();  // Instigator ActorUniqueID
      cursor.var64();  // Victim ActorUniqueID
      auto begin = cursor.offset();
      auto child = cursor.signed32();
      if (detail::SourceOnlyTelemetryActorType(child)) {
        child_begin = begin;
        child_end = cursor.offset();
      } else {
        representable = detail::SharedTelemetryActorType(child);
      }
      cursor.vars(2);  // Damage source and trade tier
      if (readTextSize() > 128) return Status::Malformed;
      break;
    }
    case Variant::CauldronUsed:
      cursor.var32();
      cursor.skip(4);  // Two little-endian shorts
      break;
    case Variant::PlayerDied:
      cursor.vars(3);  // The instigator ID here is signed int32, not ActorType.
      cursor.boolean();
      break;
    case Variant::BossKilled:
      cursor.var64();
      cursor.signed32();
      representable = !detail::SourceOnlyTelemetryActorType(cursor.signed32());
      break;
    case Variant::SlashCommand: {
      cursor.vars(2);
      auto command_size = readTextSize();
      if (command_size > 1000 || readTextSize() > 2048) return Status::Malformed;
      representable = command_size <= command_limit;
      break;
    }
    case Variant::MobBorn:
      representable = !detail::SourceOnlyTelemetryActorType(cursor.signed32());
      cursor.signed32();
      cursor.byte();
      break;
    case Variant::POICauldronUsed:
    case Variant::ComposterUsed:
      if (cursor.byte() > 25) return Status::Malformed;
      [[fallthrough]];
    case Variant::BellUsed:
      readItemId();
      break;
    case Variant::ActorDefinition:
      if (readTextSize() > 256) return Status::Malformed;
      break;
    case Variant::RaidUpdate:
      cursor.vars(2);
      cursor.boolean();
      break;
    case Variant::PiglinBarter: {
      const auto begin = cursor.offset();
      const auto id = cursor.signed32();
      item = ItemField{begin, cursor.offset(), id};
      cursor.boolean();
      break;
    }
    case Variant::PlayerWaxedOrUnwaxedCopper: {
      auto block = cursor.signed32();
      // The historic copper block type IDs are shared. This field has no
      // established block-state network-hash contract.
      representable = (block >= 595 && block <= 601) || block == 701;
      break;
    }
    case Variant::CodeBuilderRuntimeAction:
      if (readTextSize() > 16) return Status::Malformed;
      break;
    case Variant::CodeBuilderScoreboard:
      if (readTextSize() > 256) return Status::Malformed;
      cursor.signed32();
      break;
    case Variant::ItemUsed:
      readItemId();
      cursor.skip(12);  // Item aux, use method and count are fixed int32 here.
      break;
    case Variant::Empty:
      // AgentCreated, HoneyHarvested, StriderRiddenInLavaInOverworld,
      // SneakCloseToSculkSensor and CarefulRestoration have native builders.
      representable = type == 9 || type == 22 || (type >= 28 && type <= 30);
      break;
  }
  if (!cursor.finished()) return Status::Malformed;
  if (!representable) return Status::Omitted;
  std::optional<std::int32_t> target_item;
  if (item) {
    target_item = translate_item_id(item->id);
    if (!target_item) return Status::Omitted;
  }
  std::string converted(body);
  if (child_end != 0) {
    // Undefined (1) encodes as ZigZag32 byte 2. Only this field changes.
    converted.replace(child_begin, child_end - child_begin, 1, '\x02');
  }
  if (item && *target_item != item->id) {
    std::string encoded;
    if (variant == Variant::PiglinBarter) {
      const auto id = *target_item;
      wire::appendVarUInt32(encoded, (static_cast<std::uint32_t>(id) << 1) ^
                                       (id < 0 ? UINT32_MAX : 0U));
    } else {
      const auto id = static_cast<std::uint16_t>(*target_item);
      encoded.push_back(static_cast<char>(id & 0xffU));
      encoded.push_back(static_cast<char>(id >> 8));
    }
    converted.replace(item->begin, item->end - item->begin, encoded);
  }
  output.swap(converted);
  return Status::Converted;
}

}  // namespace detail

[[nodiscard]] inline P2168TelemetryStatus ConvertP2225LegacyTelemetryToP2168(
    std::string_view body, const P2168ItemBinding* binding, std::string& output) {
  return detail::ProjectP2225LegacyTelemetry(body, 512,
      [binding](std::int32_t id) -> std::optional<std::int32_t> {
        // Packet 162 advertises the shared entries using the connection's source IDs.
        if (binding && binding->FindName(id)) return id;
        return std::nullopt;
      }, output);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_LEGACY_TELEMETRY_H_
