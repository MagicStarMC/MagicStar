#include "MagicStar/PacketAdapters/P2193/P2193CraftingDirectory.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace packet_adapters;
using namespace std::string_view_literals;
using Status = P2225InventoryConversionStatus;

void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

void appendString(std::string& body, std::string_view value) {
  wire::appendVarUInt32(body, static_cast<std::uint32_t>(value.size()));
  body.append(value);
}

void appendSigned(std::string& body, std::int32_t value) {
  const auto bits = std::bit_cast<std::uint32_t>(value);
  wire::appendVarUInt32(body, (bits << 1) ^ (0U - (bits >> 31)));
}

std::optional<std::string> fixtureDigest(std::string_view bytes) {
  std::size_t offset = 0;
  const auto count = wire::readVarUInt<std::uint32_t>(bytes, offset);
  if (count == detail::kP2193SourceItemCount) return std::string(detail::kP2193CanonicalSourceItemsSha256);
  if (count == detail::kP2193ItemOrder.size()) return std::string(detail::kP2193TargetItemsSha256);
  return std::nullopt;
}

P2193PreparedItemRegistry fixtureRegistry() {
  std::string body;
  wire::appendVarUInt32(body, detail::kP2193SourceItemCount);
  const auto append_item = [&](std::int16_t id) {
    if (id == 572) appendString(body, "minecraft:lingering_potion");
    else if (id == 883) appendString(body, "minecraft:apple");
    else appendString(body, "minecraft:fixture_" + std::to_string(id));
    const auto bits = static_cast<std::uint16_t>(id);
    body.push_back(static_cast<char>(bits & 0xffU));
    body.push_back(static_cast<char>(bits >> 8));
    body.append("\0\0\x0a\0\0"sv);
  };
  for (auto id : detail::kP2193ItemOrder) append_item(id);
  for (auto id : std::array<std::int16_t, 4>{791, -1248, -1251, -1247}) append_item(id);
  P2193PreparedItemRegistry registry;
  require(PrepareP2193ItemRegistry(body, fixtureDigest, registry) == ItemRegistryStatus::Converted &&
              registry.binding, "prepare recipe fixture item binding");
  return registry;
}

std::string ingredient(std::string_view identifier, std::int32_t metadata) {
  std::string descriptor("\1\4name"sv);
  appendString(descriptor, identifier);
  appendSigned(descriptor, metadata);
  descriptor.push_back('\2');
  return descriptor;
}

std::string shaped(std::string_view name, std::string_view input, std::string_view output_item,
                   std::initializer_list<std::string_view> unlock, std::uint32_t network_id) {
  std::string recipe;
  appendString(recipe, name);
  recipe.append("\2\2\1"sv);  // 1 x 1 grid with one ingredient.
  recipe.append(input);
  recipe.push_back('\1');
  recipe.append(output_item);
  recipe.append("123456789abcdefg"sv);
  appendString(recipe, "crafting_table");
  recipe.append("\0\0\1\0\1"sv);  // Priority, symmetry and unlock header.
  wire::appendVarUInt32(recipe, static_cast<std::uint32_t>(unlock.size()));
  for (const auto alternative : unlock) recipe.append(alternative);
  wire::appendVarUInt32(recipe, network_id);
  return recipe;
}

std::string directory(std::initializer_list<std::string_view> recipes,
                      std::int32_t potion_reagent, bool clear) {
  std::string body;
  wire::appendVarUInt32(body, static_cast<std::uint32_t>(recipes.size()));
  for (const auto recipe : recipes) body.append(recipe);
  body.append(7, '\0');
  body.push_back('\1');  // One potion tuple.
  for (auto field : std::array{430, 0, potion_reagent, 0, 430, 43}) appendSigned(body, field);
  body.push_back('\0');  // No container conversions.
  body.push_back('\1');  // One material reducer with one output.
  appendSigned(body, (potion_reagent << 16) | 7);
  body.push_back('\1');
  appendSigned(body, potion_reagent);
  appendSigned(body, 3);
  body.push_back(clear ? '\1' : '\0');
  return body;
}

std::string unlocks(std::initializer_list<std::string_view> names,
                    std::string_view operation = "\2\0\0\0"sv) {
  std::string body(operation);
  wire::appendVarUInt32(body, static_cast<std::uint32_t>(names.size()));
  for (const auto name : names) appendString(body, name);
  return body;
}

}  // namespace

void runP2193CraftingDirectoryTests() {
  const auto registry = fixtureRegistry();
  P2193RecipeCatalog catalog;
  const auto convert = [&](std::string_view body, std::string& output) {
    return ConvertP2225CraftingDataToP2193(body, *registry.binding, output, catalog);
  };
  const auto convert_unlock = [&](std::string_view body, std::string& output) {
    return ConvertP2225RecipeUnlocksToP2193(body, catalog, output);
  };
  const auto apple = ingredient("minecraft:apple:0", 0);
  const auto target_apple = ingredient("minecraft:apple", 0);
  const auto old_potion = ingredient("minecraft:lingering_potion:46", 46);
  const auto target_potion = ingredient("minecraft:lingering_potion", 46);
  const auto new_potion = ingredient("minecraft:lingering_potion:47", 47);
  constexpr auto source_item = "\xe6\x0d\1\0\0\0\0"sv;
  constexpr auto target_item = "\xe4\x0d\1\0\0\0\0"sv;
  const auto retained = shaped("ordinary", apple, source_item, {old_potion, new_potion}, 2507);
  const auto new_input = shaped("new_input", new_potion, source_item, {old_potion}, 2508);
  const auto new_unlock = shaped("new_unlock", apple, source_item, {new_potion}, 2509);
  const auto source = directory({retained, new_input, new_unlock}, 879, true);
  const auto expected = directory(
      {shaped("ordinary", target_apple, target_item, {target_potion}, 2507)}, 878, true);

  std::string output;
  require(convert(source, output) == Status::Converted && output == expected &&
              catalog.Contains("ordinary") && !catalog.Contains("new_input") && !catalog.Contains("new_unlock"),
          "normalize and project recipes, rewrite tuple and reducer IDs, and publish retained names");
  auto aliased = source;
  require(convert(aliased, aliased) == Status::Converted && aliased == expected,
          "permit output to alias the unconverted recipe packet");

  for (std::size_t size = 0; size < source.size(); ++size) {
    require(convert(std::string_view(source).substr(0, size), output) == Status::Malformed &&
                output == expected && catalog.Contains("ordinary"),
            "reject truncation without replacing the recipe packet or publication");
  }
  const auto mismatch = shaped("mismatch", ingredient("minecraft:apple:1", 0), source_item, {}, 99);
  require(convert(directory({mismatch}, 879, true), output) == Status::Unsupported &&
              output == expected && catalog.Contains("ordinary"),
          "reject a name suffix whose meaning is ambiguous");
  require(convert(source + '\0', output) == Status::Malformed && output == expected,
          "reject trailing bytes");
  require(convert(std::string(kP2225InventoryBodyBudget + 1, '\0'), output) == Status::TooLarge && output == expected,
          "reject bodies larger than the inventory budget");

  const auto append = directory({shaped("appended", apple, source_item, {}, 2508)}, 879, false);
  require(convert(append, output) == Status::Converted && catalog.Contains("ordinary") && catalog.Contains("appended"),
          "append successful publications and retain previous names");
  const auto source_unlock = unlocks({"ordinary", "new_input", "appended", "ordinary", "unknown"});
  const auto expected_unlock = unlocks({"ordinary", "appended", "ordinary"});
  require(convert_unlock(source_unlock, output) == Status::Converted && output == expected_unlock,
          "retain published unlock names in source order");
  for (std::size_t size = 0; size < source_unlock.size(); ++size) {
    require(convert_unlock(std::string_view(source_unlock).substr(0, size), output) == Status::Malformed &&
                output == expected_unlock, "reject every unlock truncation without updating output");
  }
  require(convert_unlock(unlocks({"ordinary"}, "\5\0\0\0"sv), output) == Status::Unsupported &&
              output == expected_unlock, "reject unknown unlock operations");
  require(convert(directory({}, 879, true), output) == Status::Converted && !catalog.Contains("ordinary") &&
              !catalog.Contains("appended"), "clear published recipe names together with the directory");
  require(convert_unlock(source_unlock, output) == Status::Converted && output == unlocks({}),
          "remove unlock references cleared by a successful publication");
}

}  // namespace magicstar::tests
