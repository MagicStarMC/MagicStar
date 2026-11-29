#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225ActorData.h"
#include "MagicStar/PacketAdapters/P2225/P2225Actor.h"

namespace magicstar::packet_adapters {

// Bodies only; independently follows the pinned p1001/p2225 AddActor schemas.
[[nodiscard]] inline P2225ActorDataConversionStatus convertP2225AddActorToP1001(
    std::string_view body, std::string& output) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) {
    return Status::TooLarge;
  }
  detail::StartGameCursor cursor(body);
  const auto [typeOffset, typeLength] = detail::ReadP2225AddActorPrefix(cursor);
  if (!cursor.valid()) return Status::Malformed;
  auto propertiesOffset = cursor.offset();
  auto projection = detail::projectP2225ActorPropertiesToP1001(
      body, cursor, body.substr(typeOffset, typeLength));
  if (!projection.complete) {
    return projection.status;
  }
  auto linksOffset = cursor.offset();
  detail::ReadP2225ActorLinks(cursor);
  auto optionalOffset = cursor.offset();
  auto passengerOfBlock = detail::ReadP2225PassengerOfBlock(cursor);
  if (!cursor.finished()) {
    return Status::Malformed;
  }
  // p1001 has no passenger-of-block representation; dropping it would change
  // riding semantics.
  if (passengerOfBlock) {
    return Status::Unsupported;
  }
  if (projection.status != Status::Converted) {
    return projection.status;
  }
  auto envelopeSize = propertiesOffset + optionalOffset - linksOffset;
  if (projection.bytes.size() > kP2225ActorDataBodyBudget - envelopeSize) {
    return Status::TooLarge;
  }
  std::string converted(body.substr(0, propertiesOffset));
  converted.append(projection.bytes);
  converted.append(body.substr(linksOffset, optionalOffset - linksOffset));
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
