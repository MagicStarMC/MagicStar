#pragma once

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2193Actor.h"
#include "MagicStar/PacketAdapters/P2225Actor.h"

namespace magicstar::packet_adapters::p1001_backend {

inline constexpr std::uint32_t kAddActor = 13;
inline constexpr std::uint32_t kRemoveActor = 14;
inline constexpr std::uint32_t kMoveAbsoluteActor = 18;
inline constexpr std::uint32_t kSetActorData = 39;
inline constexpr std::uint32_t kMoveDeltaActor = 111;

}  // namespace magicstar::packet_adapters::p1001_backend

namespace magicstar::packet_adapters::detail {

inline constexpr std::uint32_t kP1001LastActorMetadataKey = 140;
inline constexpr std::size_t kP1001RemoveActorBodyBudget = 10;
inline constexpr std::size_t kP1001AbsoluteActorBodyBudget = 10 + 1 + 3 * sizeof(float) + 3;
inline constexpr std::size_t kP1001DeltaActorBodyBudget = 10 + 2 + 3 * sizeof(float) + 3;

struct P1001ActorMetadataSelectors {
  struct Insertion {
    std::size_t offset;
    char selector;
  };

  std::array<Insertion, kP1001LastActorMetadataKey + 1> insertions;
  std::size_t count = 0;
  bool unbound = false;
};

[[nodiscard]] inline bool IsUnboundP1001ActorMetadata(
    const P2225ActorMetadataEntry& entry, std::string_view actor_type) {
  switch (entry.key) {
    // The SDK also reserves 0, 38 and 92. Both wire codecs use those
    // positions for flags, scale and extended flags.
    case 9:
    case 10:
    case 53:
    case 54:
    case 56:
    case 74:
    case 113: // CanRideTarget is reserved in the 2225 SDK.
    case 139: return true;
    case 2:
      // Variant doubles as a block state for falling blocks. SetActorData
      // has no actor type to disambiguate the value.
      return entry.type == 2 && entry.integer != 0 &&
          (actor_type.empty() || actor_type == "minecraft:falling_block");
    case 16:
    case 23: return entry.type == 2 && entry.integer != 0;
    default: return false;
  }
}

[[nodiscard]] inline P2225ActorDataConversionStatus ReadP1001ActorMetadataSelectors(
    PacketCursor& cursor, std::string_view actor_type, P1001ActorMetadataSelectors& selectors) {
  using Status = P2225ActorDataConversionStatus;
  std::bitset<kP1001LastActorMetadataKey + 1> seen;
  const auto count = cursor.count(cursor.var32(), 3);
  for (std::uint32_t index = 0; index < count && cursor.valid(); ++index) {
    P2225ActorMetadataEntry entry;
    entry.key = cursor.var32();
    entry.type = cursor.var32();
    const auto offset = cursor.offset();
    if (!cursor.valid()) return Status::Malformed;
    if (entry.type > 8) return Status::Unsupported;
    if (entry.type == 5) {
      if (!ReadNetworkNbtCompound(cursor)) return Status::Malformed;
    } else {
      ReadP2225ActorMetadataValue(cursor, entry);
    }
    if (!cursor.valid()) return Status::Malformed;
    if (entry.key > kP1001LastActorMetadataKey) {
      selectors.unbound = true;
      continue;
    }
    if (seen.test(entry.key)) return Status::Malformed;
    seen.set(entry.key);
    if (IsUnboundP1001ActorMetadata(entry, actor_type)) selectors.unbound = true;
    selectors.insertions[selectors.count++] = {offset, static_cast<char>(entry.type)};
  }
  return cursor.valid() ? Status::Converted : Status::Malformed;
}

[[nodiscard]] inline bool ReadP1001ActorLinks(PacketCursor& cursor) {
  const auto count = cursor.count(cursor.var32(), 9);
  bool supported = true;
  for (std::uint32_t index = 0; index < count && cursor.valid(); ++index) {
    cursor.signed64();
    cursor.signed64();
    if (cursor.byte() > 2) supported = false;
    cursor.booleans(2);
    cursor.finiteFloat();
  }
  return supported;
}

[[nodiscard]] inline P2225ActorDataConversionStatus WriteP1001ActorForP2225(
    std::string_view body, const P1001ActorMetadataSelectors& selectors, std::string_view suffix,
    std::string& output) {
  using Status = P2225ActorDataConversionStatus;
  const auto extra = selectors.count + suffix.size();
  if (extra > kP2225ActorDataBodyBudget - body.size()) return Status::TooLarge;

  std::string converted;
  converted.reserve(body.size() + extra);
  std::size_t copied = 0;
  for (std::size_t index = 0; index < selectors.count; ++index) {
    const auto [offset, selector] = selectors.insertions[index];
    converted.append(body.substr(copied, offset - copied));
    converted.push_back(selector);
    copied = offset;
  }
  converted.append(body.substr(copied));
  converted.append(suffix);
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters::detail

namespace magicstar::packet_adapters {

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP1001AddActorToP2225(
    std::string_view body, std::string& output) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;

  detail::PacketCursor identifiers(body);
  identifiers.signed64();
  if (identifiers.var64() == 0) return Status::Malformed;

  detail::PacketCursor cursor(body);
  const auto [type_offset, type_length] = detail::ReadP2225AddActorPrefix(cursor);
  if (!cursor.valid()) return Status::Malformed;
  const auto actor_type = body.substr(type_offset, type_length);
  detail::P1001ActorMetadataSelectors selectors;
  const auto metadata_status = detail::ReadP1001ActorMetadataSelectors(cursor, actor_type, selectors);
  if (metadata_status != Status::Converted) return metadata_status;
  const auto properties_start = cursor.offset();
  detail::ReadP2225ActorProperties(cursor);
  const auto properties_size = cursor.offset() - properties_start;
  const auto supported_links = detail::ReadP1001ActorLinks(cursor);
  if (!cursor.finished()) return Status::Malformed;

  // The native 2225 catalog contains the existing curated vanilla name list.
  // Synced property indices need an actor definition binding.
  if (selectors.unbound || !supported_links || properties_size != 2 ||
      !std::binary_search(detail::kP2193ActorTypes.begin(), detail::kP2193ActorTypes.end(), actor_type)) {
    return Status::Unsupported;
  }
  constexpr std::string_view no_passenger_of_block("\0", 1);
  return detail::WriteP1001ActorForP2225(body, selectors, no_passenger_of_block, output);
}

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP1001ActorDataToP2225(
    std::string_view body, std::string& output) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;

  detail::PacketCursor cursor(body);
  if (cursor.var64() == 0) return Status::Malformed;
  detail::P1001ActorMetadataSelectors selectors;
  const auto metadata_status = detail::ReadP1001ActorMetadataSelectors(cursor, {}, selectors);
  if (metadata_status != Status::Converted) return metadata_status;
  const auto properties_start = cursor.offset();
  detail::ReadP2225ActorProperties(cursor);
  const auto properties_size = cursor.offset() - properties_start;
  cursor.var64();
  if (!cursor.finished()) return Status::Malformed;
  if (selectors.unbound || properties_size != 2) return Status::Unsupported;
  return detail::WriteP1001ActorForP2225(body, selectors, {}, output);
}

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP1001RemoveActorToP2225(
    std::string_view body, std::string& output) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > detail::kP1001RemoveActorBodyBudget) return Status::TooLarge;
  detail::PacketCursor cursor(body);
  cursor.signed64();
  if (!cursor.finished()) return Status::Malformed;
  output.assign(body);
  return Status::Converted;
}

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP1001AbsoluteActorMotionToP2225(
    std::string_view body, std::string& output) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > detail::kP1001AbsoluteActorBodyBudget) return Status::TooLarge;
  detail::PacketCursor cursor(body);
  if (cursor.var64() == 0) return Status::Malformed;
  const auto flags = cursor.byte();
  for (unsigned axis = 0; axis < 3; ++axis) cursor.finiteFloat();
  cursor.skip(3);
  if (!cursor.finished()) return Status::Malformed;
  // The 26.32 and 26.60 SDK headers have the same four packed flag bits.
  if ((flags & ~0x0fU) != 0) return Status::Unsupported;
  output.assign(body);
  return Status::Converted;
}

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP1001DeltaActorMotionToP2225(
    std::string_view body, std::string& output) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > detail::kP1001DeltaActorBodyBudget) return Status::TooLarge;
  detail::PacketCursor cursor(body);
  if (cursor.var64() == 0) return Status::Malformed;
  const auto runtime_size = cursor.offset();
  const auto flags = cursor.little16();
  if (!cursor.valid()) return Status::Malformed;
  if ((flags & ~0x03ffU) != 0) return Status::Unsupported;

  std::string converted(body.substr(0, runtime_size));
  converted.reserve(body.size() + 9);
  for (unsigned index = 0; index < 6; ++index) {
    const auto present = (flags & (1U << index)) != 0;
    converted.push_back(present ? '\1' : '\0');
    if (!present) continue;
    const auto start = cursor.offset();
    if (index < 3) {
      cursor.finiteFloat();
    } else {
      cursor.skip(1);
    }
    if (!cursor.valid()) return Status::Malformed;
    converted.append(body.substr(start, cursor.offset() - start));
  }
  if (!cursor.finished()) return Status::Malformed;

  // LeviLamina 26.32 gives bit 6 to completion and bit 9 to ground.
  for (const auto index : {9U, 7U, 8U, 6U}) {
    converted.push_back((flags & (1U << index)) != 0 ? '\1' : '\0');
  }
  converted.push_back('\0');  // This packed source has no interpolation tick count.
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
