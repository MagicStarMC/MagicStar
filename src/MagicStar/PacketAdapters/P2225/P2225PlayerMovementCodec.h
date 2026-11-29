#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_PLAYER_MOVEMENT_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_PLAYER_MOVEMENT_H_

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters {

enum class PlayerMovementConversionStatus {
  Converted,
  Malformed,
  Unsupported,
  TooLarge
};
inline constexpr std::size_t kPlayerMovementByteBudget = 1024;

struct P2225MovePlayerLayout {
  std::size_t presenceOffset = 0;
  std::uint8_t mode = 0;
  bool hasTeleport = false;
};

namespace movement_detail {

class MovementCursor {
 public:
  explicit MovementCursor(std::string_view bytes) : bytes_(bytes) {}
  bool Var64() {
    return wire::readVarUInt<std::uint64_t>(bytes_, offset_).has_value();
  }
  std::optional<std::uint8_t> Byte() {
    if (offset_ == bytes_.size()) return std::nullopt;
    return static_cast<std::uint8_t>(bytes_[offset_++]);
  }
  std::optional<bool> Boolean() {
    auto value = Byte();
    if (!value || *value > 1) return std::nullopt;
    return *value != 0;
  }
  bool Skip(std::size_t width) {
    if (bytes_.size() - offset_ < width) return false;
    offset_ += width;
    return true;
  }
  bool Float() {
    if (bytes_.size() - offset_ < 4 ||
        !std::isfinite(
            std::bit_cast<float>(wire::little32(bytes_.substr(offset_, 4)))))
      return false;
    offset_ += 4;
    return true;
  }
  std::optional<std::uint8_t> MovePlayerPrefix() {
    if (!Var64()) return std::nullopt;
    for (unsigned index = 0; index < 6; ++index) {
      if (!Float()) return std::nullopt;
    }
    auto mode = Byte();
    if (!mode || *mode > 3 || !Boolean() || !Var64()) return std::nullopt;
    return mode;
  }
  std::size_t Offset() const { return offset_; }
  bool Finished() const { return offset_ == bytes_.size(); }

 private:
  std::string_view bytes_;
  std::size_t offset_ = 0;
};

struct MovePlayerView {
  std::size_t presence_offset = 0;
  std::uint8_t mode = 0;
  bool has_teleport = false;
};

inline PlayerMovementConversionStatus ParseMovePlayer(std::string_view body,
                                                      MovePlayerView& view) {
  using Status = PlayerMovementConversionStatus;
  if (body.size() > kPlayerMovementByteBudget) return Status::TooLarge;
  MovementCursor cursor(body);
  auto mode = cursor.MovePlayerPrefix();
  if (!mode) return Status::Malformed;
  auto presence_offset = cursor.Offset();
  auto present = cursor.Boolean();
  // Native presence is independent of mode; representability belongs to
  // targets.
  if (!present || (*present && !cursor.Skip(8)) || !cursor.Var64() ||
      !cursor.Finished())
    return Status::Malformed;
  view = {presence_offset, *mode, *present};
  return Status::Converted;
}

inline PlayerMovementConversionStatus WriteMovePlayerToP1001(
    std::string_view body, const MovePlayerView& view, std::string& output) {
  if (view.has_teleport != (view.mode == 2)) {
    return PlayerMovementConversionStatus::Unsupported;
  }
  std::string converted(body.substr(0, view.presence_offset));
  converted.append(body.substr(view.presence_offset + 1));
  output.swap(converted);
  return PlayerMovementConversionStatus::Converted;
}

inline PlayerMovementConversionStatus WriteMovePlayerToP2168(
    std::string_view body, const MovePlayerView&, std::string& output) {
  std::string converted(body);
  output.swap(converted);
  return PlayerMovementConversionStatus::Converted;
}

struct MoveActorDeltaView {
  std::size_t runtime_size = 0;
  std::size_t ticks_offset = 0;
  std::array<std::string_view, 6> values{};
  std::uint16_t flags = 0;
  bool force_completion = false;
};

inline PlayerMovementConversionStatus ParseMoveActorDelta(
    std::string_view body, MoveActorDeltaView& view) {
  using Status = PlayerMovementConversionStatus;
  if (body.size() > kPlayerMovementByteBudget) return Status::TooLarge;
  MovementCursor cursor(body);
  if (!cursor.Var64()) return Status::Malformed;
  MoveActorDeltaView parsed;
  parsed.runtime_size = cursor.Offset();
  for (unsigned index = 0; index < parsed.values.size(); ++index) {
    auto present = cursor.Boolean();
    if (!present) return Status::Malformed;
    if (!*present) continue;
    auto value_offset = cursor.Offset();
    if (index < 3 ? !cursor.Float() : !cursor.Skip(1)) return Status::Malformed;
    parsed.values[index] =
        body.substr(value_offset, cursor.Offset() - value_offset);
    parsed.flags |= static_cast<std::uint16_t>(1U << index);
  }
  for (unsigned index = 0; index < 3; ++index) {
    auto enabled = cursor.Boolean();
    if (!enabled) return Status::Malformed;
    if (*enabled) parsed.flags |= static_cast<std::uint16_t>(0x40U << index);
  }
  auto force_completion = cursor.Boolean();
  if (!force_completion) return Status::Malformed;
  parsed.force_completion = *force_completion;
  parsed.ticks_offset = cursor.Offset();
  if (!cursor.Var64() || !cursor.Finished()) return Status::Malformed;
  view = parsed;
  return Status::Converted;
}

inline PlayerMovementConversionStatus WriteMoveActorDeltaToP1001(
    std::string_view body, const MoveActorDeltaView& view,
    std::string& output) {
  if (view.force_completion) return PlayerMovementConversionStatus::Unsupported;
  // P1001 owns interpolation; its flags cannot express native tick timing.
  std::string converted(body.substr(0, view.runtime_size));
  converted.push_back(static_cast<char>(view.flags & 0xffU));
  converted.push_back(static_cast<char>(view.flags >> 8));
  for (auto value : view.values) converted.append(value);
  output.swap(converted);
  return PlayerMovementConversionStatus::Converted;
}

inline PlayerMovementConversionStatus WriteMoveActorDeltaToP2168(
    std::string_view body, const MoveActorDeltaView& view,
    std::string& output) {
  // P2168 has every native optional and boolean, but no interpolation ticks.
  std::string converted(body.substr(0, view.ticks_offset));
  output.swap(converted);
  return PlayerMovementConversionStatus::Converted;
}

template <auto WriteTarget>
inline PlayerMovementConversionStatus ConvertMovePlayer(std::string_view body,
                                                        std::string& output) {
  MovePlayerView view;
  auto status = ParseMovePlayer(body, view);
  if (status != PlayerMovementConversionStatus::Converted) return status;
  return WriteTarget(body, view, output);
}

template <auto WriteTarget>
inline PlayerMovementConversionStatus ConvertMoveActorDelta(
    std::string_view body, std::string& output) {
  MoveActorDeltaView view;
  auto status = ParseMoveActorDelta(body, view);
  if (status != PlayerMovementConversionStatus::Converted) return status;
  return WriteTarget(body, view, output);
}

inline PlayerMovementConversionStatus ConvertP1001MovePlayerBodyToP2225(
    std::string_view body, std::string& output) {
  using Status = PlayerMovementConversionStatus;
  if (body.size() > kPlayerMovementByteBudget) return Status::TooLarge;
  MovementCursor cursor(body);
  auto mode = cursor.MovePlayerPrefix();
  if (!mode) return Status::Malformed;
  auto presence_offset = cursor.Offset();
  if ((*mode == 2 && !cursor.Skip(8)) || !cursor.Var64() ||
      !cursor.Finished()) {
    return Status::Malformed;
  }
  if (body.size() == kPlayerMovementByteBudget) return Status::TooLarge;
  std::string converted(body.substr(0, presence_offset));
  converted.push_back(*mode == 2 ? '\x01' : '\0');
  converted.append(body.substr(presence_offset));
  output.swap(converted);
  return Status::Converted;
}

inline PlayerMovementConversionStatus ConvertP1001MovePlayerFrameToP2225(
    std::string_view frame, std::string& output) {
  using Status = PlayerMovementConversionStatus;
  if (frame.size() > kPlayerMovementByteBudget) return Status::TooLarge;
  std::size_t header_size = 0;
  auto header = wire::readVarUInt<std::uint32_t>(frame, header_size);
  if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 19)
    return Status::Malformed;
  std::string body;
  auto status =
      ConvertP1001MovePlayerBodyToP2225(frame.substr(header_size), body);
  if (status != Status::Converted) return status;
  if (body.size() > kPlayerMovementByteBudget - header_size)
    return Status::TooLarge;
  std::string converted(frame.substr(0, header_size));
  converted.append(body);
  output.swap(converted);
  return Status::Converted;
}

}  // namespace movement_detail

[[nodiscard]] inline PlayerMovementConversionStatus
ConvertP2225MovePlayerToP2168(std::string_view body, std::string& output) {
  return movement_detail::ConvertMovePlayer<
      movement_detail::WriteMovePlayerToP2168>(body, output);
}

[[nodiscard]] inline PlayerMovementConversionStatus
ConvertP2225MoveActorDeltaToP2168(std::string_view body, std::string& output) {
  return movement_detail::ConvertMoveActorDelta<
      movement_detail::WriteMoveActorDeltaToP2168>(body, output);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_PLAYER_MOVEMENT_H_
