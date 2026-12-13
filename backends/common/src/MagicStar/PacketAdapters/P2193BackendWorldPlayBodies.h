#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/P2193PlayerControls.h"

namespace magicstar::packet_adapters {
namespace detail {

inline constexpr std::size_t kP2193WorldPlayBodyBudget = 64 * 1024;

[[nodiscard]] inline bool ValidateP2193Hotbar(std::string_view body) {
  // The slot takes at most five bytes. The native handler resolves the slot and window.
  return body.size() <= 7 && ValidateP2193PlayerControlRequest(48, body, 0);
}

[[nodiscard]] inline bool ValidateP2193GameRulesChanged(std::string_view body) {
  PacketCursor cursor(body);
  const auto ruleCount = cursor.count(cursor.var32(), 4);
  for (std::uint32_t index = 0; index < ruleCount && cursor.valid(); ++index) {
    const auto name = cursor.readString();
    if (name.empty() || name.find('\0') != std::string_view::npos) return false;
    (void)cursor.boolean();  // The server's editability setting is only published to the client.
    switch (cursor.var32()) {
    case 0: break;  // Null carries no value.
    case 1: (void)cursor.boolean(); break;
    case 2: (void)cursor.little32(); break;
    case 3: (void)cursor.finiteFloat(); break;
    default: return false;
    }
  }
  return cursor.finished();
}

[[nodiscard]] inline bool ValidateP2193PlayerFog(std::string_view body) {
  PacketCursor cursor(body);
  const auto fogCount = cursor.count(cursor.var32(), 2);
  for (std::uint32_t index = 0; index < fogCount && cursor.valid(); ++index) {
    const auto fog = cursor.readString();
    if (fog.empty() || fog.find('\0') != std::string_view::npos) return false;
  }
  return cursor.finished();
}

[[nodiscard]] inline bool ValidateP2193CurrentStructureFeature(std::string_view body) {
  PacketCursor cursor(body);
  const auto feature = cursor.readString();
  // An empty identifier tells the client it has left the feature.
  return cursor.finished() && feature.find('\0') == std::string_view::npos;
}

}  // namespace detail

[[nodiscard]] inline bool ValidateP2193BackendWorldPlayIngressBody(
    std::uint32_t id, std::string_view body) {
  return id == 48 && detail::ValidateP2193Hotbar(body);
}

[[nodiscard]] inline bool ValidateP2193BackendWorldPlayEgressBody(
    std::uint32_t id, std::string_view body) {
  if (body.size() > detail::kP2193WorldPlayBodyBudget) return false;
  switch (id) {
  case 48: return detail::ValidateP2193Hotbar(body);
  case 72: return detail::ValidateP2193GameRulesChanged(body);
  case 160: return detail::ValidateP2193PlayerFog(body);
  case 314: return detail::ValidateP2193CurrentStructureFeature(body);
  default: return false;
  }
}

}  // namespace magicstar::packet_adapters
