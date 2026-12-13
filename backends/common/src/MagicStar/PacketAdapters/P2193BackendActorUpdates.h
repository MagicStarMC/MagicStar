#pragma once

#include <cstdint>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225ActorDataCodec.h"
#include "MagicStar/PacketAdapters/P2225PlayerMovementCodec.h"

namespace magicstar::packet_adapters {

// Converted authorizes passthrough of the complete native SetActorData body.
[[nodiscard]] inline P2225ActorDataConversionStatus ValidateP2193SetActorDataForP2225(
    std::string_view body) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;

  detail::StartGameCursor cursor(body);
  (void)cursor.var64();  // Actor runtime ID.
  const auto metadataCount = cursor.count(cursor.var32(), 4);
  bool unsupportedMetadata = false;
  for (std::uint32_t index = 0; index < metadataCount && cursor.valid(); ++index) {
    detail::P2225ActorMetadataEntry entry;
    const auto headerStatus = detail::ReadP2225ActorMetadataHeader(cursor, entry);
    if (headerStatus != Status::Converted) return headerStatus;
    detail::ReadP2225ActorMetadataValue(cursor, entry);
    if (!cursor.valid()) return Status::Malformed;

    // Integer key 23 needs a block binding. Nonzero integer key 16 can carry a
    // minecart display block, but SetActorData has no actor type to resolve it.
    if (entry.key > 143 || (entry.type == 2 &&
        (entry.key == 23 || (entry.key == 16 && entry.integer != 0)))) {
      unsupportedMetadata = true;
    }
    if (entry.type == 5) {
      detail::StartGameCursor nbt(body.substr(entry.value_offset, entry.end - entry.value_offset));
      if (!detail::ReadNetworkNbtCompound(nbt) || !nbt.finished()) return Status::Malformed;
    }
  }
  detail::ReadP2225ActorProperties(cursor);
  (void)cursor.var64();  // Tick.
  if (!cursor.finished()) return Status::Malformed;
  return unsupportedMetadata ? Status::Unsupported : Status::Converted;
}

// Both versions carry the six optionals, four movement flags and interpolation ticks.
[[nodiscard]] inline PlayerMovementConversionStatus ValidateP2193MoveActorDeltaForP2225(
    std::string_view body) {
  movement_detail::MoveActorDeltaView view;
  return movement_detail::ParseMoveActorDelta(body, view);
}

[[nodiscard]] inline PlayerMovementConversionStatus ValidateP2193SetActorMotionForP2225(
    std::string_view body) {
  using Status = PlayerMovementConversionStatus;
  if (body.size() > kPlayerMovementByteBudget) return Status::TooLarge;

  movement_detail::MovementCursor cursor(body);
  if (!cursor.Var64() || !cursor.Float() || !cursor.Float() || !cursor.Float() ||
      !cursor.Var64() || !cursor.Finished()) {
    return Status::Malformed;
  }
  return Status::Converted;
}

[[nodiscard]] inline PlayerMovementConversionStatus ValidateP2193CorrectPlayerMovePredictionForP2225(
    std::string_view body) {
  using Status = PlayerMovementConversionStatus;
  if (body.size() > kPlayerMovementByteBudget) return Status::TooLarge;

  movement_detail::MovementCursor cursor(body);
  const auto predictionType = cursor.Byte();
  if (!predictionType) return Status::Malformed;
  // Position and delta each have three components. Rotation has two.
  for (unsigned component = 0; component < 8; ++component) {
    if (!cursor.Float()) return Status::Malformed;
  }
  const auto hasVehicleAngularVelocity = cursor.Boolean();
  if (!hasVehicleAngularVelocity || (*hasVehicleAngularVelocity && !cursor.Float()) ||
      !cursor.Boolean() || !cursor.Var64() || !cursor.Finished()) {
    return Status::Malformed;
  }
  return *predictionType <= 1 ? Status::Converted : Status::Unsupported;
}

}  // namespace magicstar::packet_adapters
