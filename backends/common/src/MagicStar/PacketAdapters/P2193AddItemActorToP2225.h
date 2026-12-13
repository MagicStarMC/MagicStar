#pragma once

#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2193ItemToP2225.h"
#include "MagicStar/PacketAdapters/P2225Actor.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2193AddItemActorToP2225(
    std::string_view body, std::string& output, const P2193ToP2225ItemBinding& binding) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
  detail::P2225ActorEnvelope view;
  const auto status = detail::ReadP2225AddItemActor(body, view);
  if (status != Status::Converted) return status;

  for (const auto& entry : view.metadata) {
    // A carried-item binding cannot authorize block IDs in actor metadata.
    if (entry.key > 143 || (entry.type == 2 &&
        (entry.key == 23 || (entry.key == 16 && entry.integer != 0))))
      return Status::Unsupported;
    if (entry.type == 5) {
      detail::StartGameCursor nbt(body.substr(entry.value_offset, entry.end - entry.value_offset));
      if (!detail::ReadNetworkNbtCompound(nbt) || !nbt.finished()) return Status::Malformed;
    }
  }

  const auto item = detail::WriteP2225ItemInstanceNewForClient(view.item, binding);
  if (!item) return Status::Unsupported;
  const auto converted_size = body.size() - view.item.raw_bytes.size() + item->size();
  if (converted_size > kP2225ActorDataBodyBudget) return Status::TooLarge;
  std::string converted;
  converted.reserve(converted_size);
  converted.append(body.substr(0, view.item_offset));
  converted.append(*item);
  converted.append(body.substr(view.item_end));
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
