#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_ACTOR_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_ACTOR_H_
#include <bit>
#include <optional>
#include <string>

#include "MagicStar/PacketAdapters/P2225Animate.h"
#include "MagicStar/PacketAdapters/P2168Item.h"
#include "MagicStar/PacketAdapters/P2225Actor.h"
namespace magicstar::packet_adapters {

namespace detail {
inline P2225ActorDataConversionStatus WriteP2168ActorEnvelope(
    std::string_view body, const P2225ActorEnvelope& view, std::string& output,
    const P2168ItemBinding* binding) {
  using Status = P2225ActorDataConversionStatus;
  std::string converted;
  auto append = [&](std::string_view bytes) {
    if (bytes.size() > kP2225ActorDataBodyBudget - converted.size())
      return false;
    converted.append(bytes);
    return true;
  };
  std::size_t copied = 0;
  if (view.item_end != 0) {
    if (!binding) return Status::Unsupported;
    auto item = WriteP2168ItemInstanceNew(view.item, *binding);
    if (!item) return Status::Unsupported;
    if (!append(body.substr(0, view.item_offset)) || !append(*item))
      return Status::TooLarge;
    copied = view.item_end;
  }
  for (const auto& entry : view.metadata) {
    const bool has_display_tile = entry.key == 16 && entry.type == 2 && entry.integer != 0;
    // Other actor types can use this slot for values unrelated to block IDs.
    if (entry.key > 143 ||
        (has_display_tile && CanonicalP2225DisplayMinecartType(view.actor_type).empty()))
      return Status::Unsupported;
    if (has_display_tile || (entry.key == 23 && entry.type == 2)) {
      auto mapped = ProjectP2225BlockNetworkIdToP2168(
          std::bit_cast<std::uint32_t>(entry.integer));
      if (!mapped) return Status::Unsupported;
      if (!append(body.substr(copied, entry.value_offset - copied)))
        return Status::TooLarge;
      std::string encoded;
      auto bits = *mapped;
      wire::appendVarUInt32(encoded, (bits << 1) ^ (0U - (bits >> 31)));
      if (!append(encoded)) return Status::TooLarge;
      copied = entry.end;
    }
  }
  if (view.passenger_end != 0) {
    // Preserve the spawn for recipients that cannot represent a block seat.
    if (!append(body.substr(copied, view.passenger_offset - copied)))
      return Status::TooLarge;
    copied = view.passenger_end;
  }
  if (!append(body.substr(copied))) return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}
}  // namespace detail
[[nodiscard]] inline P2225ActorDataConversionStatus
ConvertP2225AddPlayerToP2168(std::string_view body, std::string& output,
                             const P2168ItemBinding& binding) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
  detail::P2225ActorEnvelope view;
  auto status = detail::ReadP2225AddPlayer(body, view);
  if (status != Status::Converted) return status;
  return detail::WriteP2168ActorEnvelope(body, view, output, &binding);
}
[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2225AddActorToP2168(
    std::string_view body, std::string& output) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
  detail::P2225ActorEnvelope view;
  auto status = detail::ReadP2225AddActor(body, view);
  if (status != Status::Converted) return status;
  return detail::WriteP2168ActorEnvelope(body, view, output, nullptr);
}
[[nodiscard]] inline P2225ActorDataConversionStatus
ConvertP2225AddItemActorToP2168(std::string_view body, std::string& output,
                                const P2168ItemBinding& binding) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
  detail::P2225ActorEnvelope view;
  auto status = detail::ReadP2225AddItemActor(body, view);
  if (status != Status::Converted) return status;
  return detail::WriteP2168ActorEnvelope(body, view, output, &binding);
}
[[nodiscard]] inline P2225ActorDataConversionStatus
ConvertP2225ActorDataToP2168(std::string_view body, std::string& output,
                             const P2225MinecartDisplayActor* minecart = nullptr) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
  detail::P2225ActorEnvelope view;
  auto status = detail::ReadP2225ActorData(body, view, minecart);
  if (status != Status::Converted) return status;
  return detail::WriteP2168ActorEnvelope(body, view, output, nullptr);
}
[[nodiscard]] inline P2225ActorDataConversionStatus
ConvertP2225UpdateAbilitiesToP2168(std::string_view body, std::string& output) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
  detail::StartGameCursor cursor(body);
  detail::ReadP2225AbilityData(cursor);
  if (!cursor.finished()) return Status::Malformed;
  // Native 2168 evidence corrects the pinned Go SDK's uint8 layer count.
  std::string converted(body);
  output.swap(converted);
  return Status::Converted;
}
[[nodiscard]] inline AnimateConversionStatus ConvertP2225AnimateToP2168(
    std::string_view body, std::string& output) {
  using Status = AnimateConversionStatus;
  if (body.size() > kAnimateBodyBudget) return Status::TooLarge;
  auto end = detail::readAnimatePrefix(body);
  if (!end || body.size() - *end != 1) return Status::Malformed;
  if (static_cast<std::uint8_t>(body[*end]) != 0) return Status::Unsupported;
  std::string converted(body.substr(0, *end));
  output.swap(converted);
  return Status::Converted;
}
[[nodiscard]] inline AnimateConversionStatus ConvertP2168AnimateFrameToP2225(
    std::string_view frame, std::string& output) {
  return detail::ConvertLegacyAnimateFrameToP2225(frame, output);
}
}  // namespace magicstar::packet_adapters
#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_ACTOR_H_
