#ifndef MAGICSTAR_PACKET_ADAPTERS_P944_BIOMES_H_
#define MAGICSTAR_PACKET_ADAPTERS_P944_BIOMES_H_

#include <algorithm>
#include <array>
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

namespace detail {
enum class LegacyBiomeClimate { Snow, Spores, SporesOptionalId, Nbt };

struct LegacyNbtBiome {
  std::array<std::uint32_t, 5> climate;
  std::uint32_t water;
  bool rain;
  std::string_view tags;
  std::uint32_t tag_count;
};

[[nodiscard]] inline bool WriteLegacyNbtBiome(
    std::string& output, std::string_view name, const LegacyNbtBiome& biome,
    const std::vector<std::string_view>& dictionary) {
  auto text = [&](std::string_view value) {
    wire::appendVarUInt32(output, static_cast<std::uint32_t>(value.size()));
    output.append(value);
  };
  auto tag = [&](char type, std::string_view key) {
    output.push_back(type);
    text(key);
  };
  auto number = [&](std::string_view key, std::uint32_t bits) {
    tag(5, key);
    for (unsigned shift = 0; shift < 32; shift += 8)
      output.push_back(static_cast<char>(bits >> shift));
  };
  // Header, fixed fields, list count and both the record and root terminators.
  constexpr std::size_t fixedBudget = 256;
  if (output.size() > kP944BiomeBodyBudget - fixedBudget ||
      name.size() > kP944BiomeBodyBudget - fixedBudget - output.size()) return false;
  tag(10, name);
  number("temperature", biome.climate[0]);
  number("downfall", biome.climate[1]);
  number("depth", biome.climate[3]);
  number("height", biome.climate[4]);
  for (const auto key : {"red_spores", "blue_spores", "ash", "white_ash"})
    number(key, 0);
  constexpr std::array waterKeys{"waterColorB", "waterColorG", "waterColorR", "waterColorA"};
  for (unsigned i = 0; i < waterKeys.size(); ++i)
    number(waterKeys[i], std::bit_cast<std::uint32_t>(
        static_cast<float>((biome.water >> (8U * i)) & 0xffU) / 255.0f));
  tag(1, "rain");
  output.push_back(static_cast<char>(biome.rain));
  if (biome.tag_count) {
    tag(9, "tags");
    output.push_back(8); // String elements with signed NBT list length.
    wire::appendVarUInt32(output, biome.tag_count << 1U);
    for (std::size_t offset = 0; offset < biome.tags.size(); offset += 2) {
      const auto index = static_cast<unsigned char>(biome.tags[offset]) |
          (static_cast<unsigned>(static_cast<unsigned char>(biome.tags[offset + 1])) << 8U);
      const auto value = dictionary[index];
      if (output.size() > kP944BiomeBodyBudget - 7 ||
          value.size() > kP944BiomeBodyBudget - 7 - output.size()) return false;
      text(value);
    }
  }
  output.push_back('\0');
  return true;
}

// Generation records have their own block references and version-dependent
// nested schemas. These projections only cover server-generated terrain.
template <LegacyBiomeClimate Climate>
[[nodiscard]] inline P944BiomeStatus ConvertP2225ServerBiomes(
    std::string_view body, std::string& output) {
  using Status = P944BiomeStatus;
  if (body.size() > kP944BiomeBodyBudget) return Status::TooLarge;
  P2225InventoryCursor cursor(body);
  const auto count = cursor.var32();
  if (!cursor.countFits(count, 31)) return Status::Malformed;
  if (count > 65536) return Status::TooLarge;
  std::string converted;
  std::size_t copied = 0;
  if constexpr (Climate == LegacyBiomeClimate::Spores || Climate == LegacyBiomeClimate::SporesOptionalId) {
    constexpr std::size_t rowGrowth = Climate == LegacyBiomeClimate::SporesOptionalId ? 13 : 12;
    if (count > (kP944BiomeBodyBudget - body.size()) / rowGrowth) return Status::TooLarge;
    converted.reserve(body.size() + rowGrowth * static_cast<std::size_t>(count));
  }
  std::vector<std::uint16_t> names;
  names.reserve(count);
  std::vector<LegacyNbtBiome> nbtBiomes;
  if constexpr (Climate == LegacyBiomeClimate::Nbt) nbtBiomes.reserve(count);
  std::uint32_t largest_reference = 0;
  bool has_references = false;
  auto reference = [&]() {
    const auto index = ReadP2225ItemFixed16(cursor);
    largest_reference = std::max(largest_reference, static_cast<std::uint32_t>(index));
    has_references = true;
    return index;
  };
  std::unordered_set<std::int16_t> ids;
  for (std::uint32_t biome = 0; biome < count; ++biome) {
    names.push_back(reference());
    const auto idOffset = cursor.offset();
    const auto id = std::bit_cast<std::int16_t>(ReadP2225ItemFixed16(cursor));
    if (id < -1 || (id != -1 && !ids.insert(id).second)) return Status::Malformed;
    if constexpr (Climate == LegacyBiomeClimate::SporesOptionalId) {
      converted.append(body.substr(copied, idOffset - copied));
      converted.push_back(static_cast<char>(id >= 0));
      if (id >= 0) converted.append(body.substr(idOffset, 2));
      copied = cursor.offset();
    }
    LegacyNbtBiome nbt{};
    for (unsigned value = 0; value < 5; ++value) {
      const auto begin = cursor.offset();
      const auto bytes = cursor.take(4);
      if (!cursor.valid() || !std::isfinite(std::bit_cast<float>(wire::little32(bytes))))
        return Status::Malformed;
      if constexpr (Climate == LegacyBiomeClimate::Nbt) nbt.climate[value] = wire::little32(bytes);
      if constexpr (Climate == LegacyBiomeClimate::Spores || Climate == LegacyBiomeClimate::SporesOptionalId) {
        if (value == 2) {
          converted.append(body.substr(copied, begin - copied));
          // The newer foliage-snow factor has no older field. Keep the four
          // old particle densities neutral for this non-generating profile.
          converted.append(16, '\0');
          copied = cursor.offset();
        }
      }
    }
    const auto water = cursor.take(4);
    const auto rain = cursor.boolean();
    if (cursor.boolean()) {
      const auto tags = cursor.var32();
      if (!cursor.countFits(tags, 2)) return Status::Malformed;
      const auto tagsOffset = cursor.offset();
      for (std::uint32_t tag = 0; tag < tags; ++tag) reference();
      if constexpr (Climate == LegacyBiomeClimate::Nbt) {
        nbt.tag_count = tags;
        nbt.tags = body.substr(tagsOffset, cursor.offset() - tagsOffset);
      }
    }
    const auto generation = cursor.boolean();
    if (!cursor.valid()) return Status::Malformed;
    if (generation) return Status::UnsupportedGeneration;
    if constexpr (Climate == LegacyBiomeClimate::Nbt) {
      nbt.water = wire::little32(water);
      nbt.rain = rain;
      nbtBiomes.push_back(nbt);
    }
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
  if constexpr (Climate == LegacyBiomeClimate::Nbt) {
    converted.assign("\x0a\0", 2); // Unnamed network NBT root compound.
    for (std::size_t index = 0; index < nbtBiomes.size(); ++index)
      if (!WriteLegacyNbtBiome(converted, dictionary[names[index]], nbtBiomes[index], dictionary))
        return Status::TooLarge;
    converted.push_back('\0');
  } else if constexpr (Climate == LegacyBiomeClimate::Spores || Climate == LegacyBiomeClimate::SporesOptionalId) {
    converted.append(body.substr(copied));
  } else {
    converted.assign(body);
  }
  output.swap(converted);
  return Status::Converted;
}
} // namespace detail

[[nodiscard]] inline P944BiomeStatus ConvertP2225ServerBiomesToP944(
    std::string_view body, std::string& output) {
  return detail::ConvertP2225ServerBiomes<detail::LegacyBiomeClimate::Snow>(body, output);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P944_BIOMES_H_
