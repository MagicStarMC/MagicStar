#ifndef MAGICSTAR_PACKET_ADAPTERS_P944_BIOMES_H_
#define MAGICSTAR_PACKET_ADAPTERS_P944_BIOMES_H_

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

namespace magicstar::packet_adapters {

enum class P944BiomeStatus { Converted, Malformed, UnsupportedGeneration, TooLarge };
inline constexpr std::size_t kP944BiomeBodyBudget = 8U * 1024U * 1024U;

// A non-generating client receives the same definition envelope in 944/2225.
// Generation data changed in 975 and 1001; this profile refuses it without
// claiming to parse or project its nested block references.
[[nodiscard]] inline P944BiomeStatus ConvertP2225ServerBiomesToP944(
    std::string_view body, std::string& output) {
  using Status = P944BiomeStatus;
  if (body.size() > kP944BiomeBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  const auto count = cursor.var32();
  if (!cursor.countFits(count, 31)) return Status::Malformed;
  if (count > 65536) return Status::TooLarge;
  std::vector<std::uint16_t> names;
  names.reserve(count);
  std::uint32_t largest_reference = 0;
  bool has_references = false;
  auto reference = [&]() {
    const auto index = detail::ReadP2225ItemFixed16(cursor);
    largest_reference = std::max(largest_reference, static_cast<std::uint32_t>(index));
    has_references = true;
    return index;
  };
  std::unordered_set<std::int16_t> ids;
  for (std::uint32_t biome = 0; biome < count; ++biome) {
    names.push_back(reference());
    const auto id = std::bit_cast<std::int16_t>(detail::ReadP2225ItemFixed16(cursor));
    if (id < -1 || (id != -1 && !ids.insert(id).second)) return Status::Malformed;
    for (unsigned value = 0; value < 5; ++value) {
      const auto bytes = cursor.take(4);
      if (!cursor.valid() || !std::isfinite(std::bit_cast<float>(wire::little32(bytes))))
        return Status::Malformed;
    }
    cursor.take(4);
    cursor.boolean();
    if (cursor.boolean()) {
      const auto tags = cursor.var32();
      if (!cursor.countFits(tags, 2)) return Status::Malformed;
      for (std::uint32_t tag = 0; tag < tags; ++tag) reference();
    }
    const auto generation = cursor.boolean();
    if (!cursor.valid()) return Status::Malformed;
    if (generation) return Status::UnsupportedGeneration;
  }
  const auto string_count = cursor.var32();
  if (!cursor.countFits(string_count, 1) || (has_references && largest_reference >= string_count))
    return Status::Malformed;
  if (string_count > 65536) return Status::TooLarge;
  std::vector<std::string_view> dictionary;
  dictionary.reserve(string_count);
  for (std::uint32_t index = 0; index < string_count; ++index) dictionary.push_back(cursor.slice());
  if (!cursor.finished()) return Status::Malformed;
  std::unordered_set<std::string_view> unique_names;
  for (const auto index : names)
    if (dictionary[index].empty() || !unique_names.insert(dictionary[index]).second) return Status::Malformed;
  std::string converted(body);
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P944_BIOMES_H_
