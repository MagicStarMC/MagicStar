#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_ITEM_REGISTRY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_ITEM_REGISTRY_H_

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"

namespace magicstar::packet_adapters {

enum class ItemRegistryStatus {
  Converted,
  Malformed,
  Unsupported,
  TooLarge
};
inline constexpr std::size_t kItemRegistryBodyBudget = 1024U * 1024U;
// This bounds local allocations, not the protocol's wire count.
inline constexpr std::size_t kItemRegistryEntryBudget = 8192;
using P2168ItemRegistryStatus = ItemRegistryStatus;
inline constexpr auto kP2168ItemRegistryBodyBudget = kItemRegistryBodyBudget;
inline constexpr auto kP2168ItemRegistryEntryBudget = kItemRegistryEntryBudget;

namespace detail {

struct P2225ItemRegistryEntryView {
  std::string_view name;
  std::int16_t item_id;
  bool component_based;
  std::int32_t version;
  std::string_view raw_nbt;
  std::string_view raw_entry;
};

[[nodiscard]] inline ItemRegistryStatus ReadP2225ItemRegistry(
    std::string_view body, std::vector<P2225ItemRegistryEntryView>& output) {
  if (body.size() > kItemRegistryBodyBudget)
    return ItemRegistryStatus::TooLarge;
  StartGameCursor cursor(body);
  auto count = cursor.count(cursor.var32(), 8);
  if (!cursor.valid()) return ItemRegistryStatus::Malformed;
  if (count > kItemRegistryEntryBudget)
    return ItemRegistryStatus::TooLarge;
  std::vector<P2225ItemRegistryEntryView> entries;
  entries.reserve(count);
  for (std::uint32_t index = 0; index < count; ++index) {
    auto start = cursor.offset();
    auto name_size = cursor.var32();
    auto name_start = cursor.offset();
    cursor.skip(name_size);
    auto low = static_cast<std::uint16_t>(cursor.byte());
    auto high = static_cast<std::uint16_t>(cursor.byte());
    auto item_id = std::bit_cast<std::int16_t>(
        static_cast<std::uint16_t>(low | (high << 8)));
    auto component = cursor.boolean();
    auto version = cursor.signed32();
    auto nbt_start = cursor.offset();
    if (!ReadNetworkNbtCompound(cursor) || !cursor.valid())
      return ItemRegistryStatus::Malformed;
    entries.push_back({body.substr(name_start, name_size), item_id, component,
                       version,
                       body.substr(nbt_start, cursor.offset() - nbt_start),
                       body.substr(start, cursor.offset() - start)});
  }
  if (!cursor.finished()) return ItemRegistryStatus::Malformed;
  // Delay identity indexes until the entire bounded wire body is valid.
  std::vector<const P2225ItemRegistryEntryView*> sorted;
  sorted.reserve(entries.size());
  for (const auto& entry : entries) sorted.push_back(&entry);
  std::sort(sorted.begin(), sorted.end(),
            [](auto left, auto right) { return left->name < right->name; });
  for (std::size_t index = 1; index < sorted.size(); ++index)
    if (sorted[index - 1]->name == sorted[index]->name)
      return ItemRegistryStatus::Malformed;
  std::sort(sorted.begin(), sorted.end(), [](auto left, auto right) {
    return left->item_id < right->item_id;
  });
  for (std::size_t index = 1; index < sorted.size(); ++index)
    if (sorted[index - 1]->item_id == sorted[index]->item_id)
      return ItemRegistryStatus::Malformed;
  output.swap(entries);
  return ItemRegistryStatus::Converted;
}

}  // namespace detail
}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_ITEM_REGISTRY_H_
