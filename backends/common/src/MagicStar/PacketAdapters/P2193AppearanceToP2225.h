#pragma once

#include "MagicStar/PacketAdapters/P2168PlayerSkin.h"
#include "MagicStar/PacketAdapters/P2225Animate.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline PlayerListConversionStatus ConvertP2193PlayerListToP2225(
    std::string_view body, std::string& output) {
  using Status = PlayerListConversionStatus;
  if (body.size() > kP2225PlayerListBudget) return Status::TooLarge;
  detail::P2225RosterCursor cursor(body);
  detail::P2225RosterBudget budget{body.size()};
  detail::P2225RosterWriter bytes(budget);
  auto count = cursor.var32();
  if (count > 1000 || !cursor.countFits(count, 18)) return Status::Malformed;
  bytes.var32(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    auto start = cursor.offset();
    auto variant = cursor.var32();
    auto action = cursor.byte();
    if (!cursor.valid() || variant > 1 || action > 1 || variant == action)
      return Status::Malformed;
    (void)cursor.take(16);
    if (action == 1) {
      bytes.append(cursor.since(start));
      continue;
    }

    (void)cursor.var<std::uint64_t>();
    (void)cursor.slice();  // Username
    (void)cursor.slice();  // XUID
    bytes.append(cursor.since(start));
    // The legacy skin's PlayFab field has no player-level identity semantics.
    bytes.text({});

    start = cursor.offset();
    (void)cursor.slice();  // Platform chat ID
    (void)cursor.take(4);  // Build platform
    (void)cursor.slice();  // Skin ID
    bytes.append(cursor.since(start));
    (void)cursor.slice();  // Legacy skin PlayFab ID
    detail::P2168SkinWriter skin(bytes);
    if (!detail::ReadRosterSkinTail(cursor, skin)) return Status::Malformed;

    start = cursor.offset();
    for (unsigned flag = 0; flag < 3; ++flag) (void)cursor.boolean();
    (void)cursor.take(4);  // Player colour
    bytes.append(cursor.since(start));
  }
  if (!cursor.finished()) return Status::Malformed;
  if (budget.exceeded) return Status::TooLarge;
  auto converted = bytes.release();
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline P2168PlayerSkinStatus ConvertP2193PlayerSkinToP2225(
    std::string_view body, std::string& output) {
  return ConvertP2168PlayerSkinToP2225(body, output);
}

[[nodiscard]] inline AnimateConversionStatus ConvertP2193AnimateToP2225(
    std::string_view body, std::string& output) {
  using Status = AnimateConversionStatus;
  if (body.size() >= kAnimateBodyBudget) return Status::TooLarge;
  auto end = detail::readAnimatePrefix(body);
  if (!end || *end != body.size()) return Status::Malformed;
  std::string converted(body);
  converted.push_back('\0');
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline AnimateConversionStatus ConvertP2225AnimateToP2193(
    std::string_view body, std::string& output) {
  using Status = AnimateConversionStatus;
  if (body.size() > kAnimateBodyBudget) return Status::TooLarge;
  auto end = detail::readAnimatePrefix(body);
  if (!end || body.size() - *end != 1) return Status::Malformed;
  if (body[*end] != '\0') return Status::Unsupported;
  std::string converted(body.substr(0, *end));
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
