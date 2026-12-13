#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P2225Roster.h"

namespace magicstar::packet_adapters {
namespace p1001_backend {
inline constexpr std::uint32_t kPlayerList = 63;
inline constexpr std::uint32_t kPlayerSkin = 93;
}

using P1001PlayerUuid = std::array<char, 16>;
inline constexpr std::uint32_t kP1001RosterLimit = 1000;

enum class P1001PlayerRosterAction { Add, Remove };

struct P1001PlayerRosterUpdate {
  P1001PlayerRosterAction action;
  std::set<P1001PlayerUuid> entries;
};

namespace detail {

[[nodiscard]] inline std::optional<P1001PlayerUuid> P1001PlayerUuidFromWire(std::string_view bytes) {
  P1001PlayerUuid uuid{};
  if (bytes.size() != uuid.size()) return std::nullopt;
  std::ranges::copy(bytes, uuid.begin());
  return uuid;
}

[[nodiscard]] inline bool IsP1001SharedPlayerPlatform(std::uint32_t platform) {
  switch (std::bit_cast<std::int32_t>(platform)) {
    case -1:
    case 1:
    case 2:
    case 3:
    case 4:
    case 8:
    case 9:
    case 11:
    case 12:
    case 13:
    case 15: return true;
    default: return false;
  }
}

[[nodiscard]] inline std::optional<std::array<char, 4>> P1001SkinColour(std::string_view text) {
  if (text == "#0") return std::array<char, 4>{};
  if ((text.size() != 7 && text.size() != 9) || text.front() != '#') return std::nullopt;
  std::uint32_t colour{};
  const auto* end = text.data() + text.size();
  const auto parsed = std::from_chars(text.data() + 1, end, colour, 16);
  if (parsed.ec != std::errc{} || parsed.ptr != end) return std::nullopt;
  if (text.size() == 7) colour |= 0xff000000U;
  return std::array{static_cast<char>(colour), static_cast<char>(colour >> 8),
                    static_cast<char>(colour >> 16), static_cast<char>(colour >> 24)};
}

[[nodiscard]] inline std::optional<P1001PlayerUuid> P1001SkinPackUuid(std::string_view text) {
  if (text.size() != 36) return std::nullopt;
  P1001PlayerUuid encoded{};
  std::size_t offset = 0;
  for (std::size_t index = 0; index < encoded.size(); ++index) {
    if (index == 4 || index == 6 || index == 8 || index == 10) {
      if (text[offset++] != '-') return std::nullopt;
    }
    unsigned octet{};
    const auto* start = text.data() + offset;
    const auto parsed = std::from_chars(start, start + 2, octet, 16);
    if (parsed.ec != std::errc{} || parsed.ptr != start + 2) return std::nullopt;
    encoded[(index / 8) * 8 + 7 - index % 8] = static_cast<char>(octet);
    offset += 2;
  }
  return encoded;
}

[[nodiscard]] inline std::optional<std::uint32_t> P1001PersonaType(std::string_view name) {
  // The legacy profile can identify the common pieces through Emote.
  constexpr std::uint32_t common_count = 28;
  for (std::uint32_t index = 0; index < common_count; ++index) {
    if (name == kRosterPieceNames[index] || name == kRosterShortPieceNames[index]) return index;
  }
  return std::nullopt;
}

[[nodiscard]] inline PlayerListConversionStatus ProjectP1001Persona(
    P2225RosterCursor& source, P2168SkinWriter& target) {
  using Status = PlayerListConversionStatus;
  const auto pieces = source.fixed32();
  if (!source.countFits(pieces, 5)) return Status::Malformed;
  target.Count(pieces);
  for (std::uint32_t index = 0; index < pieces; ++index) {
    const auto id = source.slice();
    const auto type = P1001PersonaType(source.slice());
    const auto pack = P1001SkinPackUuid(source.slice());
    const auto is_default = source.boolean();
    const auto product = source.slice();
    if (!source.valid()) return Status::Malformed;
    if (!type || !pack) return Status::Unsupported;
    target.Piece(id, *type, {pack->data(), pack->size()}, is_default, product);
  }
  const auto tints = source.fixed32();
  if (!source.countFits(tints, 9)) return Status::Malformed;
  target.Count(tints);
  for (std::uint32_t index = 0; index < tints; ++index) {
    const auto type = P1001PersonaType(source.slice());
    const auto count = source.fixed32();
    if (!source.valid()) return Status::Malformed;
    if (count != 4 || !type) return Status::Unsupported;
    std::array<char, 16> colours{};
    for (std::size_t colour = 0; colour < 4; ++colour) {
      const auto encoded = P1001SkinColour(source.slice());
      if (!source.valid()) return Status::Malformed;
      if (!encoded) return Status::Unsupported;
      std::ranges::copy(*encoded, colours.begin() + colour * encoded->size());
    }
    constexpr std::string_view persona_prefix = "persona_";
    const auto name = *type == 9 ? std::string_view("hands") : kRosterPieceNames[*type].substr(persona_prefix.size());
    target.Tint(name, {colours.data(), colours.size()});
  }
  return Status::Converted;
}

[[nodiscard]] inline PlayerListConversionStatus ProjectP1001Skin(
    P2225RosterCursor& source, P2168SkinWriter& target) {
  using Status = PlayerListConversionStatus;
  target.Text(source.slice());
  (void)source.slice();  // The old field identifies the skin in the marketplace.
  target.Text(source.slice());
  std::string_view image;
  if (!ReadRosterImage(source, image)) return Status::Malformed;
  target.Raw(image);

  const auto animations = source.fixed32();
  if (!source.countFits(animations, 21)) return Status::Malformed;
  target.Count(animations);
  for (std::uint32_t index = 0; index < animations; ++index) {
    if (!ReadRosterImage(source, image)) return Status::Malformed;
    target.Raw(image);
    const auto type = source.fixed32();
    const auto frames = source.take(sizeof(float));
    const auto expression = source.fixed32();
    if (!source.valid() || !std::isfinite(std::bit_cast<float>(wire::little32(frames)))) {
      return Status::Malformed;
    }
    if (type < 1 || type > 3 || expression > 1) return Status::Unsupported;
    target.Animation(type, frames, expression);
  }
  if (!ReadRosterImage(source, image)) return Status::Malformed;
  target.Raw(image);
  for (unsigned field = 0; field < 5; ++field) target.Text(source.slice());
  const auto arms = source.slice();
  const auto colour = P1001SkinColour(source.slice());
  if (!source.valid()) return Status::Malformed;
  if ((arms != "wide" && arms != "slim") || !colour) return Status::Unsupported;
  target.Arm(arms == "wide" ? 1 : 0);
  target.Colour({colour->data(), colour->size()});
  const auto persona = ProjectP1001Persona(source, target);
  if (persona != Status::Converted) return persona;
  for (unsigned flag = 0; flag < 5; ++flag) target.Flag(source.boolean());
  return source.valid() ? Status::Converted : Status::Malformed;
}

inline void ProjectP1001SkinTrust(P2168SkinWriter& target, bool trusted) {
  target.Trust(trusted ? "true" : "false");
  target.ProfileHash({});
}

}  // namespace detail

[[nodiscard]] inline PlayerListConversionStatus ConvertP1001ReferencePlayerListToP2225(
    std::string_view body, std::string& output, P1001PlayerRosterUpdate& update) {
  using Status = PlayerListConversionStatus;
  using namespace detail;
  if (body.size() > kP2225PlayerListBudget) return Status::TooLarge;
  P2225RosterCursor source(body);
  const auto action = source.byte();
  const auto count = source.var32();
  if (!source.valid() || action > 1 || count > kP1001RosterLimit) return Status::Malformed;
  const bool adding = action == 0;
  const auto trust_count = adding ? count : 0;
  if (trust_count > source.remaining()) return Status::Malformed;
  P2225RosterCursor entries(source.take(source.remaining() - trust_count));
  P2225RosterCursor trust(source.take(trust_count));
  if (!entries.countFits(count, P1001PlayerUuid{}.size())) return Status::Malformed;

  P1001PlayerRosterUpdate parsed{adding ? P1001PlayerRosterAction::Add : P1001PlayerRosterAction::Remove, {}};
  P2225RosterBudget budget{body.size()};
  P2225RosterWriter target(budget);
  target.var32(count);
  for (std::uint32_t index = 0; index < count; ++index) {
    const auto uuid_bytes = entries.take(P1001PlayerUuid{}.size());
    const auto uuid = P1001PlayerUuidFromWire(uuid_bytes);
    if (!uuid || !parsed.entries.insert(*uuid).second) return Status::Malformed;
    target.var32(adding ? 1 : 0);
    target.byte(action);
    target.append(uuid_bytes);
    if (!adding) continue;

    auto start = entries.offset();
    (void)entries.var<std::uint64_t>();
    (void)entries.slice();
    (void)entries.slice();
    target.append(entries.since(start));
    target.text({});  // The source has no server-verified player PlayFab ID.
    start = entries.offset();
    (void)entries.slice();
    const auto platform = entries.fixed32();
    if (!entries.valid()) return Status::Malformed;
    if (!IsP1001SharedPlayerPlatform(platform)) return Status::Unsupported;
    target.append(entries.since(start));
    P2168SkinWriter skin(target);
    const auto status = ProjectP1001Skin(entries, skin);
    if (status != Status::Converted) return status;
    ProjectP1001SkinTrust(skin, trust.boolean());
    for (unsigned flag = 0; flag < 3; ++flag) target.byte(entries.boolean());
    const auto colour = entries.take(4);
    if (!entries.valid() || !trust.valid()) return Status::Malformed;
    // The pinned 1001 reference codec writes A,R,G,B. Native 26.32 needs its own witness.
    const std::array bgra{colour[3], colour[2], colour[1], colour[0]};
    target.append({bgra.data(), bgra.size()});
  }
  if (!entries.finished() || !trust.finished()) return Status::Malformed;
  if (budget.exceeded) return Status::TooLarge;
  output = target.release();
  update = std::move(parsed);
  return Status::Converted;
}

[[nodiscard]] inline PlayerListConversionStatus ConvertP1001ReferencePlayerSkinToP2225(
    std::string_view body, std::string& output, P1001PlayerUuid& player) {
  using Status = PlayerListConversionStatus;
  using namespace detail;
  if (body.size() > kP2225PlayerListBudget) return Status::TooLarge;
  P2225RosterCursor source(body);
  const auto uuid_bytes = source.take(P1001PlayerUuid{}.size());
  const auto uuid = P1001PlayerUuidFromWire(uuid_bytes);
  if (!uuid) return Status::Malformed;
  P2225RosterBudget budget{body.size()};
  P2225RosterWriter target(budget);
  target.append(uuid_bytes);
  P2168SkinWriter skin(target);
  const auto status = ProjectP1001Skin(source, skin);
  if (status != Status::Converted) return status;
  const auto new_name = source.slice();
  const auto old_name = source.slice();
  const auto trusted = source.boolean();
  if (!source.finished()) return Status::Malformed;
  ProjectP1001SkinTrust(skin, trusted);
  target.text(new_name);
  target.text(old_name);
  if (budget.exceeded) return Status::TooLarge;
  output = target.release();
  player = *uuid;
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
