#include "MagicStar/PacketAdapters/Preview/PreviewStartup.h"
#include "MagicStar/ProtocolRegistry.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace packet_adapters::preview_startup;
using namespace std::string_literals;
using namespace std::string_view_literals;

void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

void checkNetworkSettings() {
  constexpr auto current_request = "\0\0\x08\xb1"sv;
  constexpr auto preview_request = "\0\0\x08\xd3"sv;
  require(ValidateRequestNetworkSettings(current_request, WireModel::P2225) &&
              ValidateRequestNetworkSettings(preview_request, WireModel::P2259) &&
              !ValidateRequestNetworkSettings(current_request, WireModel::P2259) &&
              !ValidateRequestNetworkSettings(preview_request, WireModel::P2225) &&
              !ValidateRequestNetworkSettings(current_request.substr(1), WireModel::P2225) &&
              !ValidateRequestNetworkSettings(current_request.substr(0, 2), WireModel::P2225) &&
              !ValidateRequestNetworkSettings(std::string(preview_request) + '\0', WireModel::P2259),
          "request settings must declare exactly the selected wire model");

  const auto native = "\x34\x12\x01\x00\x01\xc8\x00\x00\xc0\x7f"s;
  const auto preview = native + '\0';
  auto output = "xx" + native;
  require(ProjectNetworkSettings(std::string_view(output).substr(2), WireModel::P2225, WireModel::P2259, output) ==
              ProjectionStatus::Converted && output == preview,
          "settings projection must preserve every common byte, including the float payload");
  require(ProjectNetworkSettings(output, WireModel::P2259, WireModel::P2225, output) ==
              ProjectionStatus::Converted && output == native,
          "default preview settings must round-trip with aliased output");

  for (const char recovery : {'\1', '\2'}) {
    const auto selected = native + recovery;
    require(ProjectNetworkSettings(selected, WireModel::P2259, WireModel::P2225, output) ==
                ProjectionStatus::CannotRepresent && output == native,
            "active recovery has no established 2225 projection");
    require(ProjectNetworkSettings(selected, WireModel::P2259, WireModel::P2259, output) ==
                ProjectionStatus::Converted && output == selected,
            "active recovery is valid in the preview model");
    output = native;
  }
  auto badCompression = native;
  badCompression[2] = '\2';
  auto badBoolean = native;
  badBoolean[4] = '\2';
  for (const auto& malformed : {badCompression, badBoolean, native.substr(1), preview}) {
    require(ProjectNetworkSettings(malformed, WireModel::P2225, WireModel::P2259, output) ==
                ProjectionStatus::InvalidBody && output == native,
            "invalid 2225 settings must preserve the output");
  }
  require(ProjectNetworkSettings(native + '\3', WireModel::P2259, WireModel::P2225, output) ==
              ProjectionStatus::InvalidBody &&
              ProjectNetworkSettings(native, WireModel::P2259, WireModel::P2225, output) ==
                  ProjectionStatus::InvalidBody && output == native,
          "unknown and absent recovery fields are malformed in the preview model");
}

std::string blankPackList(std::uint32_t packs) {
  std::string body(1, '\0');
  packet_adapters::wire::appendVarUInt32(body, packs);
  body.append(static_cast<std::size_t>(packs) * 3 + 7, '\0');
  return body;
}

void checkResourcePackStack() {
  const auto empty = blankPackList(0);
  auto output = empty;
  require(ProjectResourcePackStack(output, WireModel::P2225, WireModel::P2259, output) ==
              ProjectionStatus::Converted && output == empty &&
              ProjectResourcePackStack(output, WireModel::P2259, WireModel::P2225, output) ==
                  ProjectionStatus::Converted && output == empty,
          "empty editor-pack selection has the same stack body in both wire models");
  for (unsigned flag = 1; flag <= 3; ++flag) {
    auto body = empty;
    body.back() = static_cast<char>(flag);
    require(ProjectResourcePackStack(body, WireModel::P2259, WireModel::P2225, output) ==
                ProjectionStatus::CannotRepresent && output == empty &&
                ProjectResourcePackStack(body, WireModel::P2225, WireModel::P2259, output) ==
                    (flag == 1 ? ProjectionStatus::CannotRepresent : ProjectionStatus::InvalidBody) &&
                output == empty,
            "editor selection flags distinguish valid but unknown mappings from invalid values");
  }
  auto unknown = empty;
  unknown.back() = '\4';
  require(ProjectResourcePackStack(unknown, WireModel::P2259, WireModel::P2225, output) ==
              ProjectionStatus::InvalidBody &&
              ProjectResourcePackStack(empty + '\0', WireModel::P2259, WireModel::P2225, output) ==
                  ProjectionStatus::InvalidBody && output == empty,
          "unknown flags and trailing bytes must preserve the output");

  const auto limit = blankPackList(65535);
  const auto above = blankPackList(65536);
  require(ProjectResourcePackStack(limit, WireModel::P2225, WireModel::P2259, output) ==
              ProjectionStatus::Converted && output == limit &&
              ProjectResourcePackStack(above, WireModel::P2225, WireModel::P2259, output) ==
                  ProjectionStatus::CapacityExceeded && output == limit &&
              packet_adapters::ReadResourcePackStack(above),
          "keep the preview metadata count separate from the current native reader");
  require(ProjectResourcePackStack(std::string(packet_adapters::kResourcePackBodyBudget + 1, '\0'),
                                   WireModel::P2259, WireModel::P2225, output) ==
              ProjectionStatus::CapacityExceeded && output == limit,
          "the pack body budget must be checked before parsing");
}

} // namespace

void runPreviewStartupTests() {
  checkNetworkSettings();
  checkResourcePackStack();
  const ProtocolRegistry registry;
  constexpr auto protocol = static_cast<int>(WireModel::P2259);
  require(registry.isKnown(protocol) && registry.isEnabled(protocol) == (registry.canonicalProtocol() == protocol),
          "a registered 26.70 client still requires an adapter on any other backend");
}

} // namespace magicstar::tests
