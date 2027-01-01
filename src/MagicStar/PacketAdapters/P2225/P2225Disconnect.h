#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/Runtime/P120Protocol.h"

namespace magicstar::packet_adapters {

struct P2225DisconnectBody {
  std::int32_t reason;
  bool has_messages;
  std::size_t reason_bytes;
  std::size_t legacy_message_offset;
  std::size_t legacy_message_bytes;
};

[[nodiscard]] inline std::optional<P2225DisconnectBody> ReadP2225DisconnectBody(
    std::string_view body) {
  detail::PacketCursor cursor(body);
  const auto reason = cursor.signed32();
  const auto reason_bytes = cursor.offset();
  const auto messages = cursor.var32();
  if (messages > 1) return std::nullopt;
  auto start = cursor.offset();
  auto end = start;
  if (messages == 0) {
    cursor.string();
    end = cursor.offset();
    if (!cursor.readString().empty()) {
      start = end;
      end = cursor.offset();
    }
  }
  if (!cursor.finished()) return std::nullopt;
  return P2225DisconnectBody{reason, messages == 0, reason_bytes, start, end - start};
}

// The shared 1.20 reason range ends before the newer deep-link failure.
inline constexpr std::int32_t kP120LastDisconnectReason = 116;

// Through 686 a visible disconnect has a single string. Never expose the
// original when the server supplied a nonempty filtered alternative.
template<std::int32_t LastReason>
[[nodiscard]] inline bool ProjectSingleMessageDisconnect(
    std::string_view body, std::string& target) {
  const auto parsed = ReadP2225DisconnectBody(body);
  if (!parsed || parsed->reason < 0 || parsed->reason > 150) return false;
  std::string projected = parsed->reason > LastReason ? std::string(1, '\0')
                                                      : std::string(body.substr(0, parsed->reason_bytes));
  projected.push_back(parsed->has_messages ? '\0' : '\1');
  projected.append(body.substr(parsed->legacy_message_offset, parsed->legacy_message_bytes));
  target.swap(projected);
  return true;
}

inline constexpr auto ProjectP2225DisconnectToP686 = ProjectSingleMessageDisconnect<121>;
inline constexpr auto ProjectP2225DisconnectToP120 = ProjectSingleMessageDisconnect<kP120LastDisconnectReason>;

[[nodiscard]] inline bool ProjectDisconnectBefore622(std::string_view body, std::string& target) {
  if (!ProjectP2225DisconnectToP120(body, target)) return false;
  detail::PacketCursor cursor(target);
  cursor.signed32();
  target.erase(0, cursor.offset());
  return true;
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

// Only the early single-string layout needs an extra field. Keep the control
// on its original connection and let BDS perform the actual disconnect.
[[nodiscard]] inline bool ConvertLegacyDisconnectToP2225(
    int protocol, std::string_view body, std::string& target) {
  if (body.size() > kBootstrapControlFrameBudget) return false;
  const bool p120 = P120ReadinessBit(protocol) != 0;
  if (p120 || protocol == 685 || protocol == 686) {
    detail::PacketCursor cursor(body);
    const bool has_reason = protocol >= 622;
    const auto reason = has_reason ? cursor.signed32() : 0;
    const auto hidden = cursor.boolean();
    if (!hidden) cursor.string();
    if (!cursor.finished() || reason < 0 || reason > (p120 ? kP120LastDisconnectReason : 121) ||
        body.size() + !has_reason + !hidden > kBootstrapControlFrameBudget) return false;
    target.assign(has_reason ? 0 : 1, '\0');
    target.append(body);
    if (!hidden) target.push_back('\0');
    return true;
  }
  if (protocol < 712 || protocol > 975 ||
      !detail::ValidateNativeDisconnectBody(body, protocol < 859 ? 121 : 124)) return false;
  target.assign(body);
  return true;
}

}  // namespace magicstar::packet_adapters
