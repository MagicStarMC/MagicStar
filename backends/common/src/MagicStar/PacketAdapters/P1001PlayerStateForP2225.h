#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/P2225PlayerMovementCodec.h"

namespace magicstar::packet_adapters::p1001_backend {

inline constexpr std::uint32_t kMovePlayer = 19;
inline constexpr std::uint32_t kUpdateAttributes = 29;
inline constexpr std::uint32_t kSetHealth = 42;
inline constexpr std::uint32_t kCorrectPlayerMovePrediction = 161;
inline constexpr std::size_t kVitalsBodyBudget = 64 * 1024;

}  // namespace magicstar::packet_adapters::p1001_backend

namespace magicstar::packet_adapters::detail {

[[nodiscard]] inline PlayerMovementConversionStatus ProjectP1001MovePlayer(
    std::string_view body, std::string& output, std::uint64_t* repositioned_player = nullptr) {
  using Status = PlayerMovementConversionStatus;
  std::string converted;
  const auto status = movement_detail::ConvertP1001MovePlayerBodyToP2225(body, converted);
  if (status != Status::Converted) return status;

  movement_detail::MovementCursor source(body);
  constexpr std::uint8_t reset_mode = 1;
  constexpr std::uint8_t teleport_mode = 2;
  const auto mode = source.MovePlayerPrefix();
  if (mode == teleport_mode) {
    constexpr std::uint32_t command_cause = 3;
    constexpr std::uint32_t undefined_actor_type = 1;
    const auto teleport = body.substr(source.Offset(), 8);
    // Other source actor types require an explicit cross-version identity.
    if (wire::little32(teleport.substr(0, 4)) != command_cause ||
        wire::little32(teleport.substr(4)) != undefined_actor_type) {
      return Status::Unsupported;
    }
  }
  if (repositioned_player) {
    *repositioned_player = 0;
    if (mode == reset_mode || mode == teleport_mode) {
      std::size_t offset = 0;
      *repositioned_player = wire::readVarUInt<std::uint64_t>(body, offset).value_or(0);
    }
  }
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline PlayerMovementConversionStatus ValidateP1001PlayerCorrection(
    std::string_view body) {
  using Status = PlayerMovementConversionStatus;
  if (body.size() > kPlayerMovementByteBudget) return Status::TooLarge;

  movement_detail::MovementCursor cursor(body);
  const auto prediction_type = cursor.Byte();
  if (!prediction_type) return Status::Malformed;
  for (unsigned index = 0; index < 8; ++index) {
    if (!cursor.Float()) return Status::Malformed;
  }
  const auto has_angular_velocity = cursor.Boolean();
  if (!has_angular_velocity || (*has_angular_velocity && !cursor.Float()) ||
      !cursor.Boolean() || !cursor.Var64() || !cursor.Finished()) {
    return Status::Malformed;
  }
  if (*prediction_type != 0 || *has_angular_velocity) return Status::Unsupported;
  return Status::Converted;
}

[[nodiscard]] inline bool ValidateP1001SharedVitals(std::uint32_t packet_id, std::string_view body) {
  PacketCursor cursor(body);
  if (packet_id == p1001_backend::kSetHealth) {
    cursor.signed32();
    return cursor.finished();
  }
  if (packet_id != p1001_backend::kUpdateAttributes || cursor.var64() == 0) return false;

  constexpr auto min_attribute_bytes = 6 * sizeof(float) + 2;
  constexpr auto min_modifier_bytes = sizeof(float) + 2 * sizeof(std::int32_t) + 3;
  const auto attribute_count = cursor.count(cursor.var32(), min_attribute_bytes);
  for (std::uint32_t index = 0; index < attribute_count && cursor.valid(); ++index) {
    for (unsigned field = 0; field < 6; ++field) cursor.finiteFloat();
    cursor.string();
    const auto modifier_count = cursor.count(cursor.var32(), min_modifier_bytes);
    for (std::uint32_t modifier = 0; modifier < modifier_count && cursor.valid(); ++modifier) {
      cursor.string();
      cursor.string();
      cursor.finiteFloat();
      const auto operation = cursor.little32();
      const auto operand = cursor.little32();
      cursor.boolean();
      if (operation > 3 || operand > 2) cursor.invalidate();
    }
  }
  cursor.var64();
  return cursor.finished();
}

}  // namespace magicstar::packet_adapters::detail
