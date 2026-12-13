#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/ResourcePackReader.h"

namespace magicstar::packet_adapters {

enum class P1001VanillaPackResponse : std::uint8_t {
  Refused = 1,
  AllPacksDownloaded = 3,
  Completed = 4,
};

[[nodiscard]] inline bool ConvertP1001VanillaPackInfoToP2225(
    std::string_view body, std::string& output) {
  if (body.size() > kResourcePackBodyBudget) return false;
  detail::ResourcePackCursor cursor(body);
  cursor.boolean();  // TexturePackRequired
  if (cursor.boolean() || cursor.boolean()) return false;
  cursor.boolean();  // ForceDisableVibrantVisuals
  if (cursor.fixed64() != 0 || cursor.fixed64() != 0) return false;
  const auto template_version = cursor.string();
  if (!template_version.empty() && template_version != "0.0.0") return false;
  const auto count_offset = cursor.offset();
  if (cursor.fixed(2) != 0 || !cursor.complete()) return false;

  // The empty count changes from a fixed uint16 to a one-byte VarUInt.
  std::string converted(body.substr(0, count_offset));
  converted.push_back('\0');
  output.swap(converted);
  return true;
}

[[nodiscard]] inline bool ValidateP1001VanillaPackStackForP2225(std::string_view body) {
  if (body.size() > kResourcePackBodyBudget) return false;
  detail::ResourcePackCursor cursor(body);
  cursor.boolean();  // TexturePackRequired
  if (cursor.var32() != 0) return false;
  cursor.string();  // BaseGameVersion
  if (cursor.fixed(4) != 0) return false;
  cursor.boolean();  // ExperimentsPreviouslyToggled
  const auto editor_packs = cursor.boolean();
  return !editor_packs && cursor.complete();
}

[[nodiscard]] inline std::optional<P1001VanillaPackResponse> ConvertP2225VanillaPackResponseToP1001(
    std::string_view body, std::string& output) {
  using Response = P1001VanillaPackResponse;
  const auto response = ReadResourcePackResponse(body);
  if (!response) return std::nullopt;
  Response native_response;
  switch (*response) {
  case 0: native_response = Response::Refused; break;
  case 2: native_response = Response::AllPacksDownloaded; break;
  case 3: native_response = Response::Completed; break;
  default: return std::nullopt;
  }
  std::string converted(3, '\0');
  converted.front() = static_cast<char>(native_response);
  output.swap(converted);
  return native_response;
}

}  // namespace magicstar::packet_adapters
