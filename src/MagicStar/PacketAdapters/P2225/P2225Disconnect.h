#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"

namespace magicstar::packet_adapters {

struct P2225DisconnectBody {
  std::int32_t reason;
  bool has_messages;
};

[[nodiscard]] inline std::optional<P2225DisconnectBody> ReadP2225DisconnectBody(
    std::string_view body) {
  detail::PacketCursor cursor(body);
  const auto reason = cursor.signed32();
  const auto messages = cursor.var32();
  if (messages > 1) return std::nullopt;
  if (messages == 0) {
    cursor.string();
    cursor.string();
  }
  if (!cursor.finished()) return std::nullopt;
  return P2225DisconnectBody{reason, messages == 0};
}

namespace detail {

[[nodiscard]] inline bool ValidateNativeDisconnectBody(std::string_view body,
                                                       std::int32_t last_reason) {
  const auto disconnect = ReadP2225DisconnectBody(body);
  return disconnect && disconnect->reason >= 0 && disconnect->reason <= last_reason;
}

}  // namespace detail
}  // namespace magicstar::packet_adapters
