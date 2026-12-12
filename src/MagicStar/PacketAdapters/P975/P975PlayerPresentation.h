#pragma once

#include <algorithm>
#include <span>
#include "MagicStar/PacketAdapters/P2225/P2225Roster.h"

namespace magicstar::packet_adapters {

enum class LegacyPlayerListColour { Absent, Present };

// Verified against gophertunnel v1.56.0 (975), not inferred from 1001:
// fixed skin counts, packet-level list action/trust, little-endian list colour.
[[nodiscard]] inline PlayerListConversionStatus ConvertP2225PlayerListToP975(
    std::string_view body, std::vector<std::string>& output,
    LegacyPlayerListColour colour = LegacyPlayerListColour::Present,
    std::span<const std::uint32_t> uwpEntries = {}) {
  using Status = PlayerListConversionStatus;
  if (body.size() > kP2225PlayerListBudget) return Status::TooLarge;
  detail::P2225RosterCursor cursor(body);
  detail::P2225RosterBudget budget{body.size()};
  auto count = cursor.var32();
  if (!cursor.valid() || count > 1000 || !cursor.countFits(count, 18))
    return Status::Malformed;
  struct Run { std::uint8_t action; std::uint32_t count = 0;
               std::string entries; std::string trust; };
  std::vector<Run> runs;
  bool unsupported = false;
  for (std::uint32_t i = 0; i < count; ++i) {
    detail::P2225RosterWriter entry(budget);
    std::uint8_t action = 0;
    bool trusted = false;
    const auto platform = !uwpEntries.empty() && uwpEntries.front() == i
        ? detail::RosterPlatform::RestoreUwp : detail::RosterPlatform::Preserve;
    if (platform == detail::RosterPlatform::RestoreUwp) uwpEntries = uwpEntries.subspan(1);
    if (!detail::ReadRosterEntry<detail::P1001SkinWriter>(
            cursor, entry, action, trusted, unsupported, platform)) return Status::Malformed;
    auto bytes = entry.release();
    if (action == 0 && bytes.size() >= 4) {
      if (colour == LegacyPlayerListColour::Present) std::reverse(bytes.end() - 4, bytes.end());
      else bytes.resize(bytes.size() - 4);
    }
    if (runs.empty() || runs.back().action != action)
      runs.push_back(Run{action, 0, {}, {}});
    auto& run = runs.back();
    ++run.count;
    run.entries.append(bytes);
    if (action == 0 && budget.charge(1)) run.trust.push_back(trusted ? 1 : 0);
  }
  if (!cursor.finished() || !uwpEntries.empty()) return Status::Malformed;
  if (unsupported) return Status::Unsupported;
  if (runs.empty()) runs.push_back(Run{0, 0, {}, {}});
  std::vector<std::string> converted;
  converted.reserve(runs.size());
  for (auto& run : runs) {
    detail::P2225RosterWriter prefix(budget);
    prefix.byte(run.action);
    prefix.var32(run.count);
    auto bytes = prefix.release();
    bytes.append(run.entries);
    bytes.append(run.trust);
    converted.push_back(std::move(bytes));
  }
  if (budget.exceeded) return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}

enum class P975PresentationStatus { kConverted, kMalformed, kUnsupported, kTooLarge };

namespace detail {
inline int P975SkinHex(char ch) {
  if (ch >= '0' && ch <= '9') return ch - '0';
  if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
  if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
  return -1;
}
inline bool P975SkinColour(std::string_view text, P2225RosterWriter& writer) {
  std::uint32_t argb = 0;
  if (text != "#0") {
    if ((text.size() != 7 && text.size() != 9) || text.front() != '#')
      return false;
    for (char ch : text.substr(1)) {
      auto nibble = P975SkinHex(ch);
      if (nibble < 0) return false;
      argb = (argb << 4) | static_cast<unsigned>(nibble);
    }
    if (text.size() == 7) argb |= 0xff000000U;
  }
  // BEARGB in the pinned native SDK is B,G,R,A on the wire.
  writer.byte(static_cast<std::uint8_t>(argb));
  writer.byte(static_cast<std::uint8_t>(argb >> 8));
  writer.byte(static_cast<std::uint8_t>(argb >> 16));
  writer.byte(static_cast<std::uint8_t>(argb >> 24));
  return true;
}
inline bool P975SkinPack(std::string_view text, P2225RosterWriter& writer) {
  if (text.size() != 36) return false;
  std::array<char, 16> uuid{};
  std::size_t index = 0;
  for (std::size_t i = 0; i < text.size();) {
    if (i == 8 || i == 13 || i == 18 || i == 23) {
      if (text[i++] != '-') return false;
      continue;
    }
    auto hi = P975SkinHex(text[i++]);
    auto lo = P975SkinHex(text[i++]);
    if (hi < 0 || lo < 0) return false;
    uuid[index++] = static_cast<char>((hi << 4) | lo);
  }
  std::reverse(uuid.begin(), uuid.begin() + 8);
  std::reverse(uuid.begin() + 8, uuid.end());
  writer.append(std::string_view(uuid.data(), uuid.size()));
  return true;
}
inline std::uint32_t P975SkinPieceType(std::string_view text) {
  for (std::uint32_t i = 0; i < 28; ++i)
    if (kRosterPieceNames[i] == text) return i;
  return 0xffffffffU;
}
}  // namespace detail

// Client trust is preserved as a claim for the native handler to authenticate;
// this codec does not establish identity, skin trust, or marketplace ownership.
[[nodiscard]] inline P975PresentationStatus ConvertP975PlayerSkinToP2225(
    std::string_view body, std::string& output) {
  using Status = P975PresentationStatus;
  if (body.size() > kP2225PlayerListBudget) return Status::kTooLarge;
  detail::P2225RosterCursor cursor(body);
  detail::P2225RosterBudget budget{body.size()};
  detail::P2225RosterWriter bytes(budget);
  bool unsupported = false;
  bytes.append(cursor.take(16));
  bytes.text(cursor.slice());
  (void)cursor.slice();  // PlayFab ID was removed from the native skin schema.
  bytes.text(cursor.slice());
  std::string_view image;
  if (!detail::ReadRosterImage(cursor, image)) return Status::kMalformed;
  bytes.append(image);
  auto count = cursor.fixed32();
  if (!cursor.countFits(count, 21)) return Status::kMalformed;
  bytes.var32(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    if (!detail::ReadRosterImage(cursor, image)) return Status::kMalformed;
    bytes.append(image);
    auto type = cursor.fixed32();
    auto frames = cursor.take(4);
    if (!cursor.valid() ||
        !std::isfinite(std::bit_cast<float>(wire::little32(frames))))
      return Status::kMalformed;
    auto expression = cursor.fixed32();
    if (type < 1 || type > 3 || expression > 1) unsupported = true;
    bytes.var32(type);
    bytes.append(frames);
    bytes.var32(expression);
  }
  if (!detail::ReadRosterImage(cursor, image)) return Status::kMalformed;
  bytes.append(image);
  for (unsigned i = 0; i < 5; ++i) bytes.text(cursor.slice());
  auto arm = cursor.slice();
  if (arm != "slim" && arm != "wide") unsupported = true;
  bytes.byte(arm == "wide" ? 1 : 0);
  if (!detail::P975SkinColour(cursor.slice(), bytes)) unsupported = true;
  count = cursor.fixed32();
  if (!cursor.countFits(count, 5)) return Status::kMalformed;
  bytes.var32(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    bytes.text(cursor.slice());
    auto type = detail::P975SkinPieceType(cursor.slice());
    if (type == 0xffffffffU) unsupported = true;
    bytes.fixed32(type);
    if (!detail::P975SkinPack(cursor.slice(), bytes)) unsupported = true;
    bytes.byte(cursor.boolean());
    bytes.text(cursor.slice());
  }
  count = cursor.fixed32();
  if (!cursor.countFits(count, 5)) return Status::kMalformed;
  bytes.var32(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    auto type = detail::P975SkinPieceType(cursor.slice());
    if (type == 0xffffffffU) unsupported = true;
    bytes.text(type < 28 ? detail::kRosterShortPieceNames[type]
                         : std::string_view{});
    auto colours = cursor.fixed32();
    if (!cursor.countFits(colours, 1)) return Status::kMalformed;
    if (colours != 4) unsupported = true;
    for (std::uint32_t c = 0; c < colours; ++c)
      if (!detail::P975SkinColour(cursor.slice(), bytes)) unsupported = true;
  }
  for (unsigned i = 0; i < 5; ++i) bytes.byte(cursor.boolean());
  auto new_name = cursor.slice();
  auto old_name = cursor.slice();
  auto trusted = cursor.boolean();
  if (!cursor.finished()) return Status::kMalformed;
  bytes.text(trusted ? "true" : "false");
  bytes.text({});  // No profile hash exists in the 975 source skin.
  bytes.text(new_name);
  bytes.text(old_name);
  if (unsupported) return Status::kUnsupported;
  if (budget.exceeded) return Status::kTooLarge;
  auto converted = bytes.release();
  output.swap(converted);
  return Status::kConverted;
}

[[nodiscard]] inline P975PresentationStatus ConvertP2225PlayerSkinToP975(
    std::string_view body, std::string& output) {
  using Status = P975PresentationStatus;
  if (body.size() > kP2225PlayerListBudget) return Status::kTooLarge;
  detail::P2225RosterCursor cursor(body);
  detail::P2225RosterBudget budget{body.size()};
  detail::P2225RosterWriter bytes(budget);
  bytes.append(cursor.take(16));
  bytes.text(cursor.slice());
  bytes.text({}); // Standalone 2225 skins have no PlayFab identifier.
  bool trusted = false, unsupported = false;
  detail::P1001SkinWriter skin(bytes, trusted, unsupported);
  if (!detail::ReadRosterSkinTail(cursor, skin)) return Status::kMalformed;
  bytes.text(cursor.slice());
  bytes.text(cursor.slice());
  bytes.byte(trusted); // 975 trust follows the two obsolete skin names.
  if (!cursor.finished()) return Status::kMalformed;
  if (unsupported) return Status::kUnsupported;
  if (budget.exceeded) return Status::kTooLarge;
  auto converted = bytes.release();
  output.swap(converted);
  return Status::kConverted;
}

// Both verified SDKs use category-prefixed Text. Unknown types are rejected;
// apply the stricter 2225 limits in both directions before preserving bytes.
[[nodiscard]] inline P975PresentationStatus ConvertP975TextBody(
    std::string_view body, std::string& output) {
  using Status = P975PresentationStatus;
  if (body.size() > 512U * 1024U) return Status::kTooLarge;
  detail::P2225RosterCursor cursor(body);
  (void)cursor.boolean();
  auto category = cursor.byte();
  auto type = cursor.byte();
  if (type > 11) return Status::kUnsupported;
  const auto expected = (type == 1 || type == 7 || type == 8) ? 1 :
                        (type == 2 || type == 3 || type == 4) ? 2 : 0;
  if (category != expected) return Status::kMalformed;
  if (category == 1 && cursor.slice().size() > 256) return Status::kTooLarge;
  auto message = cursor.slice();
  if (message.empty() || message.size() > 65536) return Status::kMalformed;
  if (category == 2) {
    auto count = cursor.var32();
    if (!cursor.valid() || count > 4) return Status::kMalformed;
    for (std::uint32_t i = 0; i < count; ++i)
      if (cursor.slice().size() > 65536) return Status::kTooLarge;
  }
  if (cursor.slice().size() > 64) return Status::kTooLarge;
  if (cursor.slice().size() > 256) return Status::kTooLarge;
  if (cursor.boolean() && cursor.slice().size() > 65536) return Status::kTooLarge;
  if (!cursor.finished()) return Status::kMalformed;
  std::string converted(body);
  output.swap(converted);
  return Status::kConverted;
}

[[nodiscard]] inline P975PresentationStatus ConvertP2225TextToP975(
    std::string_view body, std::string& output) {
  return ConvertP975TextBody(body, output);
}
[[nodiscard]] inline P975PresentationStatus ConvertP975TextToP2225(
    std::string_view body, std::string& output) {
  return ConvertP975TextBody(body, output);
}

} // namespace magicstar::packet_adapters
