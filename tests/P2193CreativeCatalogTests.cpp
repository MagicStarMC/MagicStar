#include "MagicStar/PacketAdapters/P2193/P2193CreativeCatalog.h"

#include <array>
#include <cstddef>
#include <cstdint>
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

std::optional<std::string> FixtureDigest(std::string_view body) {
  std::size_t offset = 0;
  const auto count = wire::readVarUInt<std::uint32_t>(body, offset);
  if (count == detail::kP2193SourceItemCount) {
    return std::string(detail::kP2193CanonicalSourceItemsSha256);
  }
  if (count == detail::kP2193ItemOrder.size()) {
    return std::string(detail::kP2193TargetItemsSha256);
  }
  return std::nullopt;
}

P2193PreparedItemRegistry MakeFixtureRegistry() {
  std::string body;
  wire::appendVarUInt32(body, detail::kP2193SourceItemCount);
  const auto append_item = [&](std::int16_t id) {
    const auto name = "minecraft:fixture_" + std::to_string(id);
    wire::appendVarUInt32(body, static_cast<std::uint32_t>(name.size()));
    body.append(name);
    const auto bits = static_cast<std::uint16_t>(id);
    body.push_back(static_cast<char>(bits & 0xffU));
    body.push_back(static_cast<char>(bits >> 8));
    body.append("\0\0\x0a\0\0"sv);
  };
  for (auto id : detail::kP2193ItemOrder) append_item(id);
  for (auto id : std::array<std::int16_t, 4>{791, -1248, -1251, -1247}) append_item(id);
  P2193PreparedItemRegistry registry;
  require(PrepareP2193ItemRegistry(body, FixtureDigest, registry) == ItemRegistryStatus::Converted &&
              registry.binding,
          "build a 2193 binding with the real generated translation table");
  return registry;
}

}  // namespace

void runP2193CreativeCatalogTests() {
  const auto registry = MakeFixtureRegistry();
  const auto convert = [&](std::string_view body, std::string& output) {
    return ConvertP2225CreativeContentToP2193(body, output, *registry.binding);
  };

  constexpr auto source_apple = "\xe6\x0d\1\0\0\0\0"sv;
  constexpr auto target_apple = "\xe4\x0d\1\0\0\0\0"sv;
  constexpr auto source_redstone = "\x6e\2\0\x81\1\xf6\xa1\x91\1\3x\0y"sv;
  constexpr auto target_redstone = "\x6e\2\0\x81\1\xc7\xc6\xa6\xce\3\3x\0y"sv;
  const auto make_catalog = [&](std::string_view apple, std::string_view redstone) {
    std::string body("\2\1\6planks"sv);
    body.append(apple);
    body.append("\4\0\0\0\0\0\0\0"sv);  // Anonymous group with an empty icon.
    body.append("\2\xb9\2"sv);           // Two entries, creative network ID 313.
    body.append(redstone);
    body.append("\1\0"sv);               // Second group, then creative network ID 0.
    body.append(apple);
    body.push_back('\0');                 // First group.
    return body;
  };
  const auto source = make_catalog(source_apple, source_redstone);
  const auto expected = make_catalog(target_apple, target_redstone);
  std::string output = "sentinel";
  require(convert(source, output) == Status::Converted && output == expected,
          "translate item and signed block IDs while preserving order, references and data");
  auto aliased = source;
  require(convert(aliased, aliased) == Status::Converted && aliased == expected,
          "allow the input buffer to alias the converted output");

  for (std::size_t size = 0; size < source.size(); ++size) {
    require(convert(std::string_view(source).substr(0, size), output) == Status::Malformed &&
                output == expected,
            "decline every truncation with output intact");
  }
  require(convert(source + '\0', output) == Status::Malformed && output == expected,
          "decline trailing fields");
  require(convert("\x80\0\0"sv, output) == Status::Malformed && output == expected,
          "decline noncanonical counts");

  auto malformed = source;
  malformed.back() = '\2';
  require(convert(malformed, output) == Status::Malformed && output == expected,
          "decline a group index outside the published groups");
  malformed = source;
  malformed.replace(malformed.size() - source_apple.size() - 2, 1, "\xb9\2"sv);
  require(convert(malformed, output) == Status::Malformed && output == expected,
          "decline duplicate creative network IDs");

  const auto source_only = make_catalog("\xc5\x13\1\0\0\0\0"sv, source_redstone);
  require(convert(source_only, output) == Status::Unsupported && output == expected,
          "decline a source-only item without filtering groups or entries");
  auto unsupported = make_catalog(source_apple, "\x6e\1\0\0\2\0"sv);
  require(convert(unsupported, output) == Status::Unsupported && output == expected,
          "decline an unknown block identity");
  unsupported = make_catalog(source_apple, "\0\1\0\0\xf6\xa1\x91\1\0"sv);
  require(convert(unsupported, output) == Status::Unsupported && output == expected,
          "decline a block reference in an empty item");
  unsupported = source;
  unsupported[1] = '\7';
  require(convert(unsupported, output) == Status::Unsupported && output == expected,
          "decline an unknown target group category");
  require(convert(std::string(kP2225InventoryBodyBudget + 1, '\0'), output) == Status::TooLarge &&
              output == expected,
          "apply the inventory body budget");
  require(convert("\0\0"sv, output) == Status::Converted && output == "\0\0"sv,
          "preserve an empty catalog");
}

}  // namespace magicstar::tests
