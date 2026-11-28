#pragma once

#include <utility>

#include "MagicStar/PacketAdapters/P2225BlockProjection.h"
#include "MagicStar/PacketAdapters/PacketWire.h"
#include "MagicStar/PacketAdapters/P2225ActorDataCodec.h"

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
                                 StartGameCursor& cursor) {
  using Status = P2225ActorDataConversionStatus;
  std::string converted;
  std::size_t copied = cursor.offset();
  auto projectionBudget = kP2225ActorDataBodyBudget - copied;
  bool unavailable = false;
  auto copyThrough = [&](std::size_t end) {
    auto length = end - copied;
    if (length > projectionBudget - converted.size()) {
      return false;
    }
    converted.append(body.substr(copied, length));
    copied = end;
    return true;
  };
  auto count = cursor.count(cursor.var32(), 4);
  for (std::uint32_t index = 0; index < count && cursor.valid(); ++index) {
    P2225ActorMetadataEntry entry;
    auto header_status = ReadP2225ActorMetadataHeader(cursor, entry);
    if (header_status != Status::Converted) {
      return {header_status, false, {}};
    }
    auto key = entry.key;
    auto legacyOffset = entry.selector_offset;
    // The common pinned key table ends at NameplateRenderDistanceMax (143).
    if (key > 143) {
      unavailable = true;
    }
    if (!copyThrough(legacyOffset)) {
      return {Status::TooLarge, false, {}};
    }
    copied = cursor.offset();
    ReadP2225ActorMetadataValue(cursor, entry);
    if (entry.type == 2) {
      auto value = entry.integer;
      if (!cursor.valid()) {
        return {Status::Malformed, false, {}};
      }
      if (key == 16 && value != 0) {
        unavailable = true;
      }
      if (key == 23) {
        auto target = projectP2225BlockNetworkIdToP1001(
            std::bit_cast<std::uint32_t>(value));
        if (!target) {
          unavailable = true;
        }
        auto bits = target.value_or(0);
        std::string encoded;
        wire::appendVarUInt32(encoded, (bits << 1) ^ (0U - (bits >> 31)));
        if (encoded.size() > projectionBudget - converted.size()) {
          return {Status::TooLarge, false, {}};
        }
        converted.append(encoded);
        copied = cursor.offset();
      }
    }
  }
  if (!cursor.valid()) {
    return {Status::Malformed, false, {}};
  }
  if (unavailable) {
    return {Status::Unsupported, true, {}};
  }
  if (!copyThrough(cursor.offset())) {
    return {Status::TooLarge, true, {}};
  }
  return {Status::Converted, true, std::move(converted)};
}

[[nodiscard]] inline P2225ActorPropertiesProjection
projectP2225ActorPropertiesToP1001(std::string_view body,
                                   StartGameCursor& cursor) {
  using Status = P2225ActorDataConversionStatus;
  auto start = cursor.offset();
  auto projection = projectP2225ActorMetadataToP1001(body, cursor);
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
