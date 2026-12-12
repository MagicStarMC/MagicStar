#ifndef MAGICSTAR_PACKETADAPTERS_P2225_ROSTER_H_
#define MAGICSTAR_PACKETADAPTERS_P2225_ROSTER_H_

#include <array>
#include <bit>
#include <cmath>
#include <utility>
#include <vector>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters {

enum class PlayerListConversionStatus {
  Converted,
  Malformed,
  Unsupported,
  TooLarge
};
inline constexpr std::size_t kP2225PlayerListBudget = 8U * 1024U * 1024U;

namespace detail {
class P2225RosterCursor {
 public:
  explicit P2225RosterCursor(std::string_view bytes) : mBytes(bytes) {}
  std::string_view take(std::size_t count) {
    if (!mValid || count > remaining()) {
      mValid = false;
      return {};
    }
    auto bytes = mBytes.substr(mOffset, count);
    mOffset += count;
    return bytes;
  }
  template <typename UInt>
  UInt var() {
    if (!mValid) {
      return 0;
    }
    auto value = wire::readVarUInt<UInt>(mBytes, mOffset);
    if (!value) {
      mValid = false;
      return 0;
    }
    return *value;
  }
  std::uint32_t var32() { return var<std::uint32_t>(); }
  std::uint8_t byte() {
    auto bytes = take(1);
    return bytes.empty() ? 0 : static_cast<std::uint8_t>(bytes[0]);
  }
  bool boolean() {
    auto value = byte();
    if (value > 1) {
      mValid = false;
    }
    return value != 0;
  }
  std::uint32_t fixed32() {
    auto bytes = take(4);
    return valid() ? wire::little32(bytes) : 0;
  }
  std::string_view slice() {
    auto count = var32();
    return take(count);
  }
  bool countFits(std::uint32_t count, std::size_t minimum) const {
    return valid() && count <= remaining() / minimum;
  }
  std::size_t offset() const { return mOffset; }
  std::size_t remaining() const { return mBytes.size() - mOffset; }
  std::string_view since(std::size_t start) const {
    return mBytes.substr(start, mOffset - start);
  }
  bool valid() const { return mValid; }
  bool finished() const { return valid() && remaining() == 0; }

 private:
  std::string_view mBytes;
  std::size_t mOffset = 0;
  bool mValid = true;
};

// The input and every emitted body share one allocation/expansion allowance.
struct P2225RosterBudget {
  std::size_t used;
  bool exceeded = false;
  bool charge(std::size_t size) {
    if (exceeded || size > kP2225PlayerListBudget - used) {
      exceeded = true;
      return false;
    }
    used += size;
    return true;
  }
};

class P2225RosterWriter {
 public:
  explicit P2225RosterWriter(P2225RosterBudget& budget) : mBudget(budget) {}
  void append(std::string_view bytes) {
    if (mBudget.charge(bytes.size())) {
      mBytes.append(bytes);
    }
  }
  void byte(std::uint8_t value) {
    char encoded = static_cast<char>(value);
    append(std::string_view(&encoded, 1));
  }
  void var32(std::uint32_t value) {
    std::string encoded;
    wire::appendVarUInt32(encoded, value);
    append(encoded);
  }
  void fixed32(std::uint32_t value) {
    std::array<char, 4> encoded{};
    for (unsigned i = 0; i < 4; ++i) {
      encoded[i] = static_cast<char>(value >> (i * 8));
    }
    append(std::string_view(encoded.data(), encoded.size()));
  }
  void text(std::string_view value) {
    var32(static_cast<std::uint32_t>(value.size()));
    append(value);
  }
  std::string release() { return std::move(mBytes); }

 private:
  P2225RosterBudget& mBudget;
  std::string mBytes;
};

inline constexpr std::array<std::string_view, 30> kRosterPieceNames{
    "persona_unknown",   "persona_skeleton",  "persona_body",
    "persona_skin",      "persona_bottom",    "persona_feet",
    "persona_dress",     "persona_top",       "persona_high_pants",
    "persona_hand",      "persona_outerwear", "persona_facial_hair",
    "persona_mouth",     "persona_eyes",      "persona_hair",
    "persona_hood",      "persona_back",      "persona_face_accessory",
    "persona_head",      "persona_legs",      "persona_left_leg",
    "persona_right_leg", "persona_arms",      "persona_left_arm",
    "persona_right_arm", "persona_capes",     "persona_classic_skin",
    "persona_emote",     "persona_coco",      "unsupported"};
inline constexpr std::array<std::string_view, 30> kRosterShortPieceNames{
    "unknown",   "skeleton",    "body",          "skin",       "bottom",
    "feet",      "dress",       "top",           "high_pants", "hands",
    "outerwear", "facialhair",  "mouth",         "eyes",       "hair",
    "hood",      "back",        "faceaccessory", "head",       "legs",
    "leftleg",   "rightleg",    "arms",          "leftarm",    "rightarm",
    "capes",     "classicskin", "emote",         "coco",       "unsupported"};

inline bool p2225RosterTrust(std::string_view text) {
  if (text.size() != 4) {
    return false;
  }
  constexpr std::string_view expected = "true";
  for (std::size_t i = 0; i < text.size(); ++i) {
    auto ch = static_cast<unsigned char>(text[i]);
    if (ch >= 'A' && ch <= 'Z') {
      ch += 'a' - 'A';
    }
    if (ch != static_cast<unsigned char>(expected[i])) {
      return false;
    }
  }
  return true;
}

inline std::string p2225RosterColour(std::string_view colour) {
  constexpr char hex[] = "0123456789abcdef";
  std::string text = "#";
  for (std::size_t i = colour.size(); i != 0; --i) {
    auto value = static_cast<std::uint8_t>(colour[i - 1]);
    text.push_back(hex[value >> 4]);
    text.push_back(hex[value & 15]);
  }
  return text;
}

inline std::string p2225RosterPackUuid(std::string_view bytes) {
  constexpr char hex[] = "0123456789abcdef";
  std::string text;
  text.reserve(36);
  for (std::size_t i = 0; i < 16; ++i) {
    if (i == 4 || i == 6 || i == 8 || i == 10) {
      text.push_back('-');
    }
    auto value = static_cast<std::uint8_t>(bytes[(i / 8) * 8 + 7 - i % 8]);
    text.push_back(hex[value >> 4]);
    text.push_back(hex[value & 15]);
  }
  return text;
}

inline bool copyP2225RosterImage(P2225RosterCursor& cursor,
                                 P2225RosterWriter& writer) {
  auto start = cursor.offset();
  auto width = cursor.fixed32();
  auto height = cursor.fixed32();
  auto pixels = cursor.slice();
  auto area = static_cast<std::uint64_t>(width) * height;
  if (!cursor.valid() || area > kP2225PlayerListBudget / 4 ||
      area * 4 != pixels.size()) {
    return false;
  }
  writer.append(cursor.since(start));
  return true;
}

// Target policy stays here; the reader below only validates modern source data.
class P1001SkinWriter {
 public:
  P1001SkinWriter(P2225RosterWriter& bytes, bool& trusted, bool& unsupported)
      : bytes_(bytes), trusted_(trusted), unsupported_(unsupported) {}
  void Text(std::string_view value) { bytes_.text(value); }
  void Raw(std::string_view value) { bytes_.append(value); }
  void Count(std::uint32_t value) { bytes_.fixed32(value); }
  void Animation(std::uint32_t type, std::string_view frames,
                 std::uint32_t expression) {
    if (type < 1 || type > 3 || expression > 1) unsupported_ = true;
    bytes_.fixed32(type);
    bytes_.append(frames);
    bytes_.fixed32(expression);
  }
  void Arm(std::uint8_t arm) {
    if (arm > 1) unsupported_ = true;
    bytes_.text(arm == 0 ? "slim" : "wide");
  }
  void Colour(std::string_view colour) {
    auto alpha = static_cast<std::uint8_t>(colour[3]);
    if (alpha != 0 && alpha != 255) unsupported_ = true;
    bytes_.text(alpha == 0 ? "#0" : p2225RosterColour(colour.substr(0, 3)));
  }
  void Piece(std::string_view id, std::uint32_t type, std::string_view uuid,
             bool is_default, std::string_view product) {
    if (type >= kRosterPieceNames.size() || type == 28) unsupported_ = true;
    bytes_.text(id);
    bytes_.text(type < kRosterPieceNames.size() ? kRosterPieceNames[type]
                                                : std::string_view{});
    bytes_.text(p2225RosterPackUuid(uuid));
    bytes_.byte(is_default);
    bytes_.text(product);
  }
  void Tint(std::string_view name, std::string_view colours) {
    std::string_view legacy;
    for (std::size_t type = 0; type < kRosterPieceNames.size(); ++type) {
      if (name == kRosterPieceNames[type] ||
          name == kRosterShortPieceNames[type]) {
        if (type != 28) legacy = kRosterPieceNames[type];
        break;
      }
    }
    if (legacy.empty()) unsupported_ = true;
    bytes_.text(legacy);
    bytes_.fixed32(4);
    for (unsigned c = 0; c < 4; ++c)
      bytes_.text(p2225RosterColour(colours.substr(c * 4, 4)));
  }
  void Flag(bool value) { bytes_.byte(value); }
  void Trust(std::string_view value) { trusted_ = p2225RosterTrust(value); }
  void ProfileHash(std::string_view) {}

 private:
  P2225RosterWriter& bytes_;
  bool& trusted_;
  bool& unsupported_;
};

class P2168SkinWriter {
 public:
  explicit P2168SkinWriter(P2225RosterWriter& bytes) : bytes_(bytes) {}
  P2168SkinWriter(P2225RosterWriter& bytes, bool&, bool&) : bytes_(bytes) {}
  void Text(std::string_view value) { bytes_.text(value); }
  void Raw(std::string_view value) { bytes_.append(value); }
  void Count(std::uint32_t value) { bytes_.var32(value); }
  void Animation(std::uint32_t type, std::string_view frames,
                 std::uint32_t expression) {
    bytes_.var32(type);
    bytes_.append(frames);
    bytes_.var32(expression);
  }
  void Arm(std::uint8_t arm) { bytes_.byte(arm); }
  void Colour(std::string_view colour) { bytes_.append(colour); }
  void Piece(std::string_view id, std::uint32_t type, std::string_view uuid,
             bool is_default, std::string_view product) {
    bytes_.text(id);
    bytes_.fixed32(type);
    bytes_.append(uuid);
    bytes_.byte(is_default);
    bytes_.text(product);
  }
  void Tint(std::string_view name, std::string_view colours) {
    bytes_.text(name);
    bytes_.append(colours);
  }
  void Flag(bool value) { bytes_.byte(value); }
  void Trust(std::string_view value) { bytes_.text(value); }
  void ProfileHash(std::string_view value) { bytes_.text(value); }

 private:
  P2225RosterWriter& bytes_;
};

// Views borrow the source body, and only one entry is visited at a time.
inline bool ReadRosterImage(P2225RosterCursor& cursor,
                            std::string_view& image) {
  auto start = cursor.offset();
  auto width = cursor.fixed32();
  auto height = cursor.fixed32();
  auto pixels = cursor.slice();
  auto area = static_cast<std::uint64_t>(width) * height;
  if (!cursor.valid() || area > kP2225PlayerListBudget / 4 ||
      area * 4 != pixels.size())
    return false;
  image = cursor.since(start);
  return true;
}

template <typename SkinWriter>
bool ReadRosterSkinTail(P2225RosterCursor& cursor, SkinWriter& writer) {
  writer.Text(cursor.slice());
  std::string_view image;
  if (!ReadRosterImage(cursor, image)) return false;
  writer.Raw(image);
  auto animations = cursor.var32();
  if (!cursor.countFits(animations, 15)) return false;
  writer.Count(animations);
  for (std::uint32_t i = 0; i < animations; ++i) {
    if (!ReadRosterImage(cursor, image)) return false;
    writer.Raw(image);
    auto type = cursor.var32();
    auto frames = cursor.take(4);
    if (!cursor.valid() ||
        !std::isfinite(std::bit_cast<float>(wire::little32(frames))))
      return false;
    auto expression = cursor.var32();
    writer.Animation(type, frames, expression);
  }
  if (!ReadRosterImage(cursor, image)) return false;
  writer.Raw(image);
  for (unsigned i = 0; i < 5; ++i) writer.Text(cursor.slice());
  writer.Arm(cursor.byte());
  auto colour = cursor.take(4);
  if (!cursor.valid()) return false;
  writer.Colour(colour);
  auto pieces = cursor.var32();
  if (!cursor.countFits(pieces, 23)) return false;
  writer.Count(pieces);
  for (std::uint32_t i = 0; i < pieces; ++i) {
    auto id = cursor.slice();
    auto type = cursor.fixed32();
    auto uuid = cursor.take(16);
    auto is_default = cursor.boolean();
    auto product = cursor.slice();
    if (!cursor.valid()) return false;
    writer.Piece(id, type, uuid, is_default, product);
  }
  auto tints = cursor.var32();
  if (!cursor.countFits(tints, 17)) return false;
  writer.Count(tints);
  for (std::uint32_t i = 0; i < tints; ++i) {
    auto name = cursor.slice();
    auto colours = cursor.take(16);
    if (!cursor.valid()) return false;
    writer.Tint(name, colours);
  }
  for (unsigned i = 0; i < 5; ++i) writer.Flag(cursor.boolean());
  writer.Trust(cursor.slice());
  writer.ProfileHash(cursor.slice());
  return cursor.valid();
}

template <typename SkinWriter>
bool ReadRosterSkin(P2225RosterCursor& cursor, SkinWriter& writer,
                    std::string_view play_fab) {
  writer.Text(cursor.slice());
  writer.Text(play_fab);
  return ReadRosterSkinTail(cursor, writer);
}

inline bool copyP2225RosterSkin(P2225RosterCursor& cursor,
                                P2225RosterWriter& writer,
                                std::string_view play_fab, bool& trusted,
                                bool& unsupported) {
  P1001SkinWriter target(writer, trusted, unsupported);
  return ReadRosterSkin(cursor, target, play_fab);
}

enum class RosterPlatform { Preserve, RestoreUwp };

template <typename SkinWriter>
bool ReadRosterEntry(P2225RosterCursor& cursor, P2225RosterWriter& entry,
                     std::uint8_t& action, bool& trusted, bool& unsupported,
                     RosterPlatform platform = RosterPlatform::Preserve) {
  auto variant = cursor.var32();
  action = cursor.byte();
  if (!cursor.valid() || variant > 1 || action > 1 || variant == action ||
      (platform == RosterPlatform::RestoreUwp && action != 0))
    return false;
  entry.append(cursor.take(16));
  if (action == 0) {
    auto start = cursor.offset();
    (void)cursor.var<std::uint64_t>();
    (void)cursor.slice();
    (void)cursor.slice();
    entry.append(cursor.since(start));
    auto play_fab = cursor.slice();
    start = cursor.offset();
    (void)cursor.slice();
    entry.append(cursor.since(start));
    const auto build = cursor.fixed32();
    if (!cursor.valid()) return false;
    if (platform == RosterPlatform::RestoreUwp && build != 8) return false;
    entry.fixed32(platform == RosterPlatform::RestoreUwp ? 7 : build);
    SkinWriter skin(entry, trusted, unsupported);
    if (!ReadRosterSkin(cursor, skin, play_fab)) return false;
    for (unsigned b = 0; b < 3; ++b) entry.byte(cursor.boolean());
    auto colour = cursor.take(4);
    if (!cursor.valid()) return false;
    entry.append(colour);
  }
  return cursor.valid();
}
}  // namespace detail

[[nodiscard]] inline PlayerListConversionStatus convertP2225PlayerListToP1001(
    std::string_view body, std::vector<std::string>& output) {
  using Status = PlayerListConversionStatus;
  if (body.size() > kP2225PlayerListBudget) {
    return Status::TooLarge;
  }
  detail::P2225RosterCursor cursor(body);
  detail::P2225RosterBudget budget{body.size()};
  auto count = cursor.var32();
  if (!cursor.valid() || count > 1000 || !cursor.countFits(count, 18)) {
    return Status::Malformed;
  }
  struct Run {
    std::uint8_t action;
    std::uint32_t count = 0;
    std::string entries;
    std::string trust;
  };
  std::vector<Run> runs;
  bool unsupported = false;
  for (std::uint32_t i = 0; i < count; ++i) {
    detail::P2225RosterWriter entry(budget);
    std::uint8_t action = 0;
    bool trusted = false;
    if (!detail::ReadRosterEntry<detail::P1001SkinWriter>(
            cursor, entry, action, trusted, unsupported)) {
      return Status::Malformed;
    }
    if (runs.empty() || runs.back().action != action) {
      runs.push_back(Run{action, 0, {}, {}});
    }
    auto& run = runs.back();
    ++run.count;
    run.entries.append(entry.release());
    if (action == 0 && budget.charge(1)) {
      run.trust.push_back(trusted ? '\x01' : '\0');
    }
  }
  if (!cursor.finished()) {
    return Status::Malformed;
  }
  if (unsupported) {
    return Status::Unsupported;
  }
  if (runs.empty()) {
    runs.push_back(Run{0, 0, {}, {}});
  }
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
  if (budget.exceeded) {
    return Status::TooLarge;
  }
  output.swap(converted);
  return Status::Converted;
}

// Input plus emitted body share the same 8 MiB allowance as the legacy writer.
[[nodiscard]] inline PlayerListConversionStatus ConvertP2225PlayerListToP2168(
    std::string_view body, std::string& output) {
  using Status = PlayerListConversionStatus;
  if (body.size() > kP2225PlayerListBudget) return Status::TooLarge;
  detail::P2225RosterCursor cursor(body);
  detail::P2225RosterBudget budget{body.size()};
  auto count = cursor.var32();
  if (!cursor.valid() || count > 1000 || !cursor.countFits(count, 18))
    return Status::Malformed;
  detail::P2225RosterWriter converted(budget);
  converted.var32(count);
  std::string bytes = converted.release();
  for (std::uint32_t i = 0; i < count; ++i) {
    detail::P2225RosterWriter entry(budget);
    std::uint8_t action = 0;
    bool trusted = false;
    bool unsupported = false;
    if (!detail::ReadRosterEntry<detail::P2168SkinWriter>(cursor, entry, action,
                                                          trusted, unsupported))
      return Status::Malformed;
    detail::P2225RosterWriter prefix(budget);
    prefix.var32(action == 0 ? 1 : 0);
    prefix.byte(action);
    bytes.append(prefix.release());
    bytes.append(entry.release());
  }
  if (!cursor.finished()) return Status::Malformed;
  if (budget.exceeded) return Status::TooLarge;
  output.swap(bytes);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKETADAPTERS_P2225_ROSTER_H_
