#include "MagicStar/PacketAdapters/P2193/P2193TelemetryAttributes.h"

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

void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

std::string fromHex(std::string_view text) {
  const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
  std::string bytes;
  for (std::size_t offset = 0; offset < text.size(); offset += 2) {
    bytes.push_back(static_cast<char>(digit(text[offset]) * 16 + digit(text[offset + 1])));
  }
  return bytes;
}

std::optional<std::string> fixtureDigest(std::string_view body) {
  std::size_t offset = 0;
  const auto count = wire::readVarUInt<std::uint32_t>(body, offset);
  if (count == detail::kP2193SourceItemCount)
    return std::string(detail::kP2193CanonicalSourceItemsSha256);
  if (count == detail::kP2193ItemOrder.size())
    return std::string(detail::kP2193TargetItemsSha256);
  return std::nullopt;
}

P2193PreparedItemRegistry makeFixtureRegistry() {
  std::string source;
  wire::appendVarUInt32(source, detail::kP2193SourceItemCount);
  const auto appendEntry = [&source](std::int16_t id) {
    const auto name = "minecraft:fixture_" + std::to_string(id);
    wire::appendVarUInt32(source, static_cast<std::uint32_t>(name.size()));
    source.append(name);
    const auto bits = static_cast<std::uint16_t>(id);
    source.push_back(static_cast<char>(bits & 0xffU));
    source.push_back(static_cast<char>(bits >> 8));
    source.append("\0\0\x0a\0\0"sv);
  };
  for (const auto id : detail::kP2193ItemOrder) appendEntry(id);
  for (const auto id : std::array<std::int16_t, 4>{791, -1248, -1251, -1247}) appendEntry(id);
  P2193PreparedItemRegistry registry;
  require(PrepareP2193ItemRegistry(source, fixtureDigest, registry) == ItemRegistryStatus::Converted &&
              registry.binding && registry.binding->ToTargetItemId(883) == 882,
          "telemetry must use the published 2193 item map");
  return registry;
}

}  // namespace

void runP2193TelemetryAttributesTests() {
  using Telemetry = P2168TelemetryStatus;
  using Attribute = P2168AttributeLayerStatus;
  const auto registry = makeFixtureRegistry();
  const auto* binding = registry.binding.get();

  struct ItemCase { std::string_view source, target; };
  // Native variants and the captured packet 162 apple IDs 883 and 882.
  constexpr ItemCase itemCases[] = {
      {"f9011e010a087303", "f9011e010a087203"},  // POI cauldron
      {"f90120010b077303", "f90120010b077203"},  // Composter
      {"f90122010c7303", "f90122010c7203"},      // Bell
      {"f901300110e60d01", "f901300110e40d01"},  // Piglin barter
      {"f9013e01147303230100000200000004000000",  // Item used, preserving aux, method and count
       "f9013e01147203230100000200000004000000"},
  };
  std::string output;
  for (const auto& itemCase : itemCases) {
    const auto source = fromHex(itemCase.source);
    const auto target = fromHex(itemCase.target);
    require(ConvertP2225LegacyTelemetryToP2193(source, binding, output) == Telemetry::Converted &&
                output == target,
            "telemetry remaps only its identified item field");
    require(ConvertP2225LegacyTelemetryToP2193(source, nullptr, output) == Telemetry::Omitted &&
                output == target,
            "unpublished item telemetry leaves the destination intact");
    for (std::size_t size = 0; size < source.size(); ++size) {
      require(ConvertP2225LegacyTelemetryToP2193(std::string_view(source).substr(0, size), binding, output) ==
                  Telemetry::Malformed && output == target,
              "truncated item telemetry leaves the destination intact");
    }
    auto aliased = source;
    require(ConvertP2225LegacyTelemetryToP2193(aliased, binding, aliased) == Telemetry::Converted &&
                aliased == target,
            "telemetry supports in-place conversion");
  }
  require(ConvertP2225LegacyTelemetryToP2193(fromHex("f90122010c1703"), binding, output) == Telemetry::Omitted &&
              ConvertP2225LegacyTelemetryToP2193(fromHex("f90122010c0000"), binding, output) == Telemetry::Omitted,
          "telemetry omits missing items and the empty sentinel");

  auto command = fromHex("f9011601080000");
  wire::appendVarUInt32(command, 1000);
  command.append(1000, 'x');
  command.push_back('\0');
  require(ConvertP2225LegacyTelemetryToP2193(command, nullptr, output) == Telemetry::Converted && output == command &&
              ConvertP2225LegacyTelemetryToP2168(command, nullptr, output) == Telemetry::Omitted && output == command,
          "2193 uses the 1000-byte SlashCommand limit");

  // The target records round-trip in Cloudburst's pinned 2193 serializer.
  const auto update = fromHex("020d6d696e6563726166743a666f6700");
  const auto boolean = fromHex("07626f6f6c65616e00000103786f72");
  const auto legacyBoolean = fromHex(
      "07626f6f6c65616e00000103786f72000000000000000000066c696e65617200000000000000");
  const auto floating = fromHex("05666c6f617400013333b33e086f7665727269646501000080bf00");
  const auto legacyFloating = fromHex(
      "05666c6f617400013333b33e086f7665727269646501000080bf00000000000000000000066c696e65617200000000000000");
  const auto color = fromHex("05636f6c6f720002ff0000004a0000000c000000a600000003616464");
  const auto transition = fromHex(
      "0b666f675f64656e7369747901013333b33e086f7665727269646501000080bf00016666663f086f76657272696465000001000000");
  const auto target = update + '\2' + legacyBoolean + legacyFloating;
  require(ConvertP2225AttributeLayerToP2193(update + '\4' + boolean + color + floating + transition, output) ==
              Attribute::kConvertedWithOmissions && output == target,
          "2193 rewrites the count and appends the alignment to each retained attribute");
  require(ConvertP2225AttributeLayerToP2193(update + '\1' + transition, output) == Attribute::kOmitted &&
              output == target,
          "an update containing only unsupported transition records is omitted atomically");
  require(ConvertP2225AttributeLayerToP2193(update + '\1' + color + '\0', output) == Attribute::kMalformed &&
              output == target,
          "the complete body is checked even for omitted colors");

  const auto layer = fromHex("00010d6d696e6563726166743a666f6700fdffffff0000603f010000");
  const auto legacyLayer = fromHex("00010d6d696e6563726166743a666f670000fdffffff0000603f010000");
  require(ConvertP2225AttributeLayerToP2193(layer, output) == Attribute::kConverted && output == legacyLayer,
          "each legacy layer receives its absent noise-name optional");
  const auto layerFields = layer.substr(2, layer.size() - 3);
  const auto legacyLayerFields = legacyLayer.substr(2, legacyLayer.size() - 3);
  auto multipleLayers = fromHex("0002") + layerFields + '\1' + boolean + layerFields + '\1' + color;
  const auto projectedLayers = fromHex("0002") + legacyLayerFields + '\1' + legacyBoolean +
                               legacyLayerFields + '\0';
  require(ConvertP2225AttributeLayerToP2193(multipleLayers, multipleLayers) ==
              Attribute::kConvertedWithOmissions && multipleLayers == projectedLayers,
          "each layer retains its own projected count and absent noise name with aliased output");
  for (const auto bytes : {"0000"sv, "010d6d696e6563726166743a666f6700fdffffff0000603f0100"sv,
                           "030d6d696e6563726166743a666f67000201610b636c6f75645f636f6c6f72"sv}) {
    auto shared = fromHex(bytes);
    const auto before = shared;
    require(ConvertP2225AttributeLayerToP2193(shared, shared) == Attribute::kConverted && shared == before,
            "empty layers, settings and removals share their wire shape");
  }
}

}  // namespace magicstar::tests
