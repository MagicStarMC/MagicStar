#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_ACTOR_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_ACTOR_H_
#include <bit>
#include <optional>
#include <string>

#include "MagicStar/PacketAdapters/P2225/P2225Animate.h"
#include "MagicStar/PacketAdapters/P2168/P2168CatalogItems.h"
#include "MagicStar/PacketAdapters/P2168/P2168Item.h"
#include "MagicStar/PacketAdapters/P2225/P2225Actor.h"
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
    if (!item && view.hasPlayerEquipment() && view.item.item_id) item.emplace(kEmptyNetworkItem);
    if (!item) return Status::Unsupported;
    if (!append(body.substr(0, view.item_offset)) || !append(*item))
      return Status::TooLarge;
    copied = view.item_end;
  }
  const auto metadata = ProjectClassicActorMetadata<ProjectP2225BlockNetworkIdToP2168>(
      body, view.metadata, view.actor_type, ActorMetadataSelector::TypeAndSelector);
  if (!metadata || !append(body.substr(copied, view.metadata_offset - copied)) ||
      !append(*metadata)) return Status::TooLarge;
  copied = view.metadata_end;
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
  if (!view.actor_type.starts_with("minecraft:")) return Status::Unsupported;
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
  status = detail::WriteP2168ActorEnvelope(body, view, output, &binding);
  // A drop has no empty-hand presentation. Only hide a known unavailable
  // stack after checking the complete spawn, including metadata and fishing.
  if (status == Status::Unsupported && view.item.item_id && view.item.count &&
      detail::ClassifyP2168CatalogItem(view.item, binding) ==
          P2168CatalogReferenceStatus::KnownUnavailable)
    return Status::Omitted;
  return status;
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
[[nodiscard]] inline AnimateConversionStatus ConvertP2168AnimateFrameToP2225(
    std::string_view frame, std::string& output) {
  return detail::ConvertLegacyAnimateFrameToP2225(frame, output);
}
}  // namespace magicstar::packet_adapters
#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_ACTOR_H_
