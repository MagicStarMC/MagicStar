#pragma once

#include <algorithm>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2193Actor.h"
#include "MagicStar/PacketAdapters/P2193ItemToP2225.h"
#include "MagicStar/PacketAdapters/P2225Actor.h"

namespace magicstar::packet_adapters {
namespace detail {

inline bool ReadP2193AbsentPassengerOfBlock(StartGameCursor&) { return false; }

inline P2225ActorDataConversionStatus WriteP2225ActorWithAbsentPassengerOfBlock(
    std::string_view body, const P2225ActorEnvelope& view, std::string_view carried_item,
    std::string& output) {
  using Status = P2225ActorDataConversionStatus;
  for (const auto& entry : view.metadata) {
    // Key 23 needs a block binding. A nonzero key 16 is a block ID for
    // minecarts and cannot be inferred to be harmless for other actors.
    if (entry.key > 143 || (entry.type == 2 &&
        (entry.key == 23 || (entry.key == 16 && entry.integer != 0))))
      return Status::Unsupported;

    if (entry.type == 5) {
      StartGameCursor nbt(body.substr(entry.value_offset, entry.end - entry.value_offset));
      if (!ReadNetworkNbtCompound(nbt) || !nbt.finished()) return Status::Malformed;
    }
  }

  const auto converted_size = body.size() - (view.item_end - view.item_offset) + carried_item.size() + 1;
  if (converted_size > kP2225ActorDataBodyBudget) return Status::TooLarge;
  std::string converted;
  converted.reserve(converted_size);
  converted.append(body.substr(0, view.item_offset));
  converted.append(carried_item);
  converted.append(body.substr(view.item_end, view.passenger_offset - view.item_end));
  converted.push_back('\0');
  converted.append(body.substr(view.passenger_offset));
  output.swap(converted);
  return Status::Converted;
}

inline P2225ActorDataConversionStatus ReadP2193AddPlayerForP2225(
    std::string_view body, P2225ActorEnvelope& view) {
  if (body.size() >= kP2225ActorDataBodyBudget) return P2225ActorDataConversionStatus::TooLarge;
  return ReadAddPlayerEnvelope(body, view, ReadP2193AbsentPassengerOfBlock);
}

}  // namespace detail

// The pinned 2225 vanilla catalog contains every known 2193 actor type.
[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2193AddActorToP2225(
    std::string_view body, std::string& output) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() >= kP2225ActorDataBodyBudget) return Status::TooLarge;
  detail::P2225ActorEnvelope view;
  const auto status = detail::ReadAddActorEnvelope(body, view, detail::ReadP2193AbsentPassengerOfBlock);
  if (status != Status::Converted) return status;
  if (!std::binary_search(detail::kP2193ActorTypes.begin(), detail::kP2193ActorTypes.end(), view.actor_type))
    return Status::Unsupported;
  return detail::WriteP2225ActorWithAbsentPassengerOfBlock(body, view, {}, output);
}

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2193AddPlayerToP2225(
    std::string_view body, std::string& output) {
  using Status = P2225ActorDataConversionStatus;
  detail::P2225ActorEnvelope view;
  const auto status = detail::ReadP2193AddPlayerForP2225(body, view);
  if (status != Status::Converted) return status;
  // Only the empty carried descriptor is independent of item and block bindings.
  if (!detail::IsEmptyP2193ItemInstanceNew(view.item)) return Status::Unsupported;
  return detail::WriteP2225ActorWithAbsentPassengerOfBlock(body, view, view.item.raw_bytes, output);
}

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2193AddPlayerToP2225(
    std::string_view body, std::string& output, const P2193ToP2225ItemBinding& binding) {
  using Status = P2225ActorDataConversionStatus;
  detail::P2225ActorEnvelope view;
  const auto status = detail::ReadP2193AddPlayerForP2225(body, view);
  if (status != Status::Converted) return status;
  const auto carried_item = detail::WriteP2225ItemInstanceNewForClient(view.item, binding);
  if (!carried_item) return Status::Unsupported;
  return detail::WriteP2225ActorWithAbsentPassengerOfBlock(body, view, *carried_item, output);
}

}  // namespace magicstar::packet_adapters
