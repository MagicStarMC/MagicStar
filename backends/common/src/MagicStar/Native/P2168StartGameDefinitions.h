#pragma once

#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

#include "MagicStar/PacketAdapters/P2168StartGameToP2225.h"

namespace magicstar::native {

[[nodiscard]] inline std::optional<std::string> ReadP2168StartGameDefinitions(const std::filesystem::path& path) {
  using packet_adapters::detail::kP2168TargetDefinitionBytes;
  using packet_adapters::detail::kP2168TargetDefinitionSha256;
  using packet_adapters::detail::ValidateP2168TargetDefinitions;

  std::ifstream file(path, std::ios::binary);
  if (!file) return std::nullopt;

  std::string definitions(kP2168TargetDefinitionBytes, '\0');
  if (!file.read(definitions.data(), static_cast<std::streamsize>(definitions.size()))) return std::nullopt;
  if (file.peek() != std::char_traits<char>::eof() || !file.eof() || file.bad()) return std::nullopt;
  if (!ValidateP2168TargetDefinitions(definitions, kP2168TargetDefinitionSha256)) return std::nullopt;
  return definitions;
}

}  // namespace magicstar::native
