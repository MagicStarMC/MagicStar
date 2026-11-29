#pragma once

#include <utility>

#include "MagicStar/PacketAdapters/P2225/P2225BlockProjection.h"
#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P2225/P2225Actor.h"

namespace magicstar::packet_adapters {

namespace detail {

struct P2225ActorPropertiesProjection {
  P2225ActorDataConversionStatus status;
  bool complete;
  std::string bytes;
};

// The envelope must finish validation before reporting a parsed but unavailable
// value.
[[nodiscard]] inline P2225ActorPropertiesProjection
projectP2225ActorMetadataToP1001(std::string_view body,
                                 StartGameCursor& cursor,
                                 std::string_view actorType = {}) {
  using Status = P2225ActorDataConversionStatus;
  const auto start = cursor.offset();
  std::vector<P2225ActorMetadataEntry> metadata;
  const auto status = ReadP2225ActorMetadata(cursor, metadata);
  if (status != Status::Converted) return {status, false, {}};
  auto converted = ProjectClassicActorMetadata<projectP2225BlockNetworkIdToP1001>(
      body, metadata, actorType, ActorMetadataSelector::LegacyTypeOnly);
  if (!converted || converted->size() > kP2225ActorDataBodyBudget - start)
    return {Status::TooLarge, true, {}};
  return {Status::Converted, true, std::move(*converted)};
}

[[nodiscard]] inline P2225ActorPropertiesProjection
projectP2225ActorPropertiesToP1001(std::string_view body,
                                   StartGameCursor& cursor,
                                   std::string_view actorType = {}) {
  using Status = P2225ActorDataConversionStatus;
  auto start = cursor.offset();
  auto projection = projectP2225ActorMetadataToP1001(body, cursor, actorType);
  if (!projection.complete) {
    return projection;
  }
  auto propertiesOffset = cursor.offset();
  ReadP2225ActorProperties(cursor);
  if (!cursor.valid()) {
    return {Status::Malformed, false, {}};
  }
  if (projection.status != Status::Converted) {
    return projection;
  }
  auto propertiesBytes = cursor.offset() - propertiesOffset;
  if (propertiesBytes >
      kP2225ActorDataBodyBudget - start - projection.bytes.size()) {
    return {Status::TooLarge, true, {}};
  }
  projection.bytes.append(body.substr(propertiesOffset, propertiesBytes));
  return projection;
}

}  // namespace detail

// Bodies only. Both pinned schemas use the same metadata keys and
// entity-property lists.
[[nodiscard]] inline P2225ActorDataConversionStatus
convertP2225ActorDataToP1001(std::string_view body, std::string& output) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) {
    return Status::TooLarge;
  }
  detail::StartGameCursor cursor(body);
  cursor.var64();  // ActorRuntimeID
  auto propertiesOffset = cursor.offset();
  auto projection = detail::projectP2225ActorPropertiesToP1001(body, cursor);
  if (!projection.complete) {
    return projection.status;
  }
  auto tickOffset = cursor.offset();
  cursor.var64();
  if (!cursor.finished()) {
    return Status::Malformed;
  }
  if (projection.status != Status::Converted) {
    return projection.status;
  }
  auto envelopeSize = propertiesOffset + body.size() - tickOffset;
  if (projection.bytes.size() > kP2225ActorDataBodyBudget - envelopeSize) {
    return Status::TooLarge;
  }
  std::string converted(body.substr(0, propertiesOffset));
  converted.append(projection.bytes);
  converted.append(body.substr(tickOffset));
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
