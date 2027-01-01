#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_UPDATE_EQUIP_READER_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_UPDATE_EQUIP_READER_H_

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"

namespace magicstar::packet_adapters::detail {

// Native ItemDescriptor::save uses legacy names even when the advertised item
// has a modern name. The target resolves carpet to all sixteen colors.
inline constexpr std::string_view kP2225Saddle[] = {"minecraft:saddle"};
inline constexpr std::string_view kP2225Carpet[] = {"minecraft:carpet"};
inline constexpr std::string_view kP2225DefaultHorseArmor =
    "minecraft:horsearmoriron";
inline constexpr std::string_view kP2225HorseArmor[] = {
    "minecraft:horsearmorleather",  kP2225DefaultHorseArmor,
    "minecraft:horsearmorgold",     "minecraft:horsearmordiamond",
    "minecraft:copper_horse_armor", "minecraft:netherite_horse_armor"};
// 1.21.93 vanilla horse.json ends the accepted list at diamond.
inline constexpr auto kP819HorseArmor = std::span{kP2225HorseArmor}.first<4>();
inline constexpr std::string_view kP2225NautilusArmor[] = {
    "minecraft:copper_nautilus_armor", "minecraft:iron_nautilus_armor",
    "minecraft:golden_nautilus_armor", "minecraft:diamond_nautilus_armor",
    "minecraft:netherite_nautilus_armor"};

// These vanilla compounds have a closed schema. Compound order carries no
// meaning, but duplicate keys or another descriptor form change the contract.
template <std::size_t N>
[[nodiscard]] std::optional<std::array<NetworkNbtValueView, N>>
ReadP2225EquipFields(NetworkNbtValueView compound,
                     const std::string_view (&names)[N]) {
  std::array<NetworkNbtValueView, N> fields{};
  std::size_t count = 0;
  if (!VisitNetworkNbtFields(compound,
                             [&](auto name, auto value) {
                               for (std::size_t i = 0; i < N; ++i) {
                                 if (names[i] != name) continue;
                                 if (fields[i].type != 0) return false;
                                 fields[i] = value;
                                 ++count;
                                 return true;
                               }
                               return false;
                             }) ||
      count != N) {
    return std::nullopt;
  }
  return fields;
}

[[nodiscard]] inline bool MatchesP2225EquipDescriptor(
    NetworkNbtValueView descriptor, std::string_view expected_name) {
  const auto fields = ReadP2225EquipFields(descriptor, {"Name", "Aux"});
  if (!fields) return false;
  const auto& [name, aux] = *fields;
  if (name.type != 8 || aux.type != 2 || aux.payload != "\xff\x7f")
    return false;
  StartGameCursor cursor(name.payload);
  return ReadNetworkNbtString(cursor, name.payload) == expected_name;
}

[[nodiscard]] inline bool MatchesP2225EquipSlot(
    NetworkNbtValueView slot, int expected_number,
    std::string_view default_item,
    std::span<const std::string_view> accepted_items) {
  const auto fields =
      ReadP2225EquipFields(slot, {"slotNumber", "item", "acceptedItems"});
  if (!fields) return false;
  const auto& [number, item, accepted] = *fields;
  if (number.type != 3 ||
      StartGameCursor(number.payload).signed32() != expected_number ||
      !MatchesP2225EquipDescriptor(item, default_item)) {
    return false;
  }
  std::size_t index = 0;
  return VisitNetworkNbtList(
             accepted,
             [&](auto entry) {
               if (index == accepted_items.size()) return false;
               const auto wrapper = ReadP2225EquipFields(entry, {"slotItem"});
               return wrapper && MatchesP2225EquipDescriptor(
                                     wrapper->front(), accepted_items[index++]);
             }) &&
         index == accepted_items.size();
}

enum class P2225MountEquipLayout {
  Invalid,
  Saddle,
  Carpet,
  HorseArmor,
  NautilusArmor,
};

[[nodiscard]] inline P2225MountEquipLayout ReadP2225MountEquipLayout(
    std::string_view body, std::span<const std::string_view> horseArmor = kP2225HorseArmor) {
  using Layout = P2225MountEquipLayout;
  // The largest pinned vanilla window is 523 bytes with its native header.
  // One KiB leaves room for the full-width window size and entity ID.
  if (body.size() > 1024) return Layout::Invalid;
  StartGameCursor cursor(body);
  cursor.byte();  // Dynamic container ID.
  if (cursor.byte() != 12 || cursor.signed32() < 0) return Layout::Invalid;
  cursor.var64();  // The mount's signed unique ID, independent of the rider.
  if (cursor.byte() != 10 || cursor.var32() != 0 || !cursor.valid())
    return Layout::Invalid;

  const auto root = ReadP2225EquipFields(
      NetworkNbtValueView{10, body.substr(cursor.offset()), 0}, {"slots"});
  if (!root) return Layout::Invalid;
  std::array<NetworkNbtValueView, 2> slots;
  std::size_t count = 0;
  if (!VisitNetworkNbtList(root->front(),
                           [&](auto slot) {
                             if (count == slots.size() || slot.type != 10)
                               return false;
                             slots[count++] = slot;
                             return true;
                           }) ||
      count == 0) {
    return Layout::Invalid;
  }
  if (count == 1 &&
      MatchesP2225EquipSlot(slots[0], 1, kP2225Carpet[0], kP2225Carpet))
    return Layout::Carpet;
  if (!MatchesP2225EquipSlot(slots[0], 0, kP2225Saddle[0], kP2225Saddle))
    return Layout::Invalid;
  if (count == 1) return Layout::Saddle;
  if (MatchesP2225EquipSlot(slots[1], 1, kP2225DefaultHorseArmor, horseArmor))
    return Layout::HorseArmor;
  if (MatchesP2225EquipSlot(slots[1], 1, "minecraft:nautilusarmor", kP2225NautilusArmor))
    return Layout::NautilusArmor;
  return Layout::Invalid;
}

}  // namespace magicstar::packet_adapters::detail

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_UPDATE_EQUIP_READER_H_
