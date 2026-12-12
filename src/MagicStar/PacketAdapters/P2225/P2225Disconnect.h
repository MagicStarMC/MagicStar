#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"

namespace magicstar::packet_adapters {

struct P2225DisconnectBody {
  std::int32_t reason;
  bool has_messages;
  std::size_t reason_bytes;
};

[[nodiscard]] inline std::optional<P2225DisconnectBody> ReadP2225DisconnectBody(
    std::string_view body) {
  detail::PacketCursor cursor(body);
  const auto reason = cursor.signed32();
  const auto reason_bytes = cursor.offset();
  const auto messages = cursor.var32();
  if (messages > 1) return std::nullopt;
  if (messages == 0) {
    cursor.string();
    cursor.string();
  }
  if (!cursor.finished()) return std::nullopt;
  return P2225DisconnectBody{reason, messages == 0, reason_bytes};
}

// 818 and 819 end at FailedToJoinExperience (121). Use their Unknown
// value for newer reasons and keep the native message variant byte-for-byte.
[[nodiscard]] inline bool ProjectP2225DisconnectReasonToP1219x(
    std::string_view body, std::string& target) {
  const auto parsed = ReadP2225DisconnectBody(body);
  if (!parsed || parsed->reason <= 121 || parsed->reason > 150) return false;
  std::string projected(1, '\0');
  projected.append(body.substr(parsed->reason_bytes));
  target.swap(projected);
  return true;
}

namespace detail {

[[nodiscard]] inline bool ValidateNativeDisconnectBody(std::string_view body,
                                                       std::int32_t last_reason) {
  const auto disconnect = ReadP2225DisconnectBody(body);
  return disconnect && disconnect->reason >= 0 && disconnect->reason <= last_reason;
}

}  // namespace detail
}  // namespace magicstar::packet_adapters
