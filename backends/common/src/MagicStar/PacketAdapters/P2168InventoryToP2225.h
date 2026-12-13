#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2168ActorMetadata.h"
#include "MagicStar/PacketAdapters/P2168BlockProjectionToP2225.h"
#include "MagicStar/PacketAdapters/P2168Inventory.h"
#include "MagicStar/PacketAdapters/P2168ItemRegistryToP2225.h"
#include "MagicStar/PacketAdapters/P2193Item.h"
#include "MagicStar/PacketAdapters/P2225Actor.h"

namespace magicstar::packet_adapters {
namespace detail {

[[nodiscard]] inline bool IsCanonicalP2168EmptyInventoryItem(
    const P2225ItemInstanceNewView& item) {
  return item.raw_bytes == std::string_view("\0\0\0\0\0\0\0\0", 8);
}

inline void AppendP2168InventoryItemForP2225(
    const P2225ItemInstanceNewView& item, P2168InventoryWriter& writer,
    const P2168ToP2225ItemBinding& binding, bool& supported) {
  if (!supported) return;
  if (item.item_id == 0) {
    supported = IsCanonicalP2168EmptyInventoryItem(item);
    if (supported) writer.Append(item.raw_bytes);
    return;
  }
  const auto client_id = binding.ToClientItemId(item.item_id);
  const auto block_id = item.block_network_id == 0
                            ? std::optional<std::uint32_t>{0}
                            : ProjectP2168ExactBlockNetworkIdToP2225(item.block_network_id);
  supported = client_id.has_value() && block_id.has_value();
  if (supported) writer.Append(WriteItemInstanceNewWithIds(item, *client_id, *block_id));
}

[[nodiscard]] inline P2168InventoryStatus ConvertP2168EquipmentToP2225(
    std::string_view body, std::string& output,
    const P2168ToP2225ItemBinding& binding, P2225EquipmentLayout layout) {
  using Status = P2168InventoryStatus;
  if (body.size() > kP2168InventoryBodyBudget) return Status::TooLarge;
  P2168InventoryWriter writer;
  bool supported = true;
  const auto status = VisitP2225Equipment(
      body, layout,
      [&](std::string_view bytes) {
        writer.Append(bytes);
        return Status::Converted;
      },
      [&](const P2225ItemInstanceNewView& item) {
        AppendP2168InventoryItemForP2225(item, writer, binding, supported);
        return Status::Converted;
      });
  if (status != Status::Converted) return status;
  return FinishP2168Inventory(writer, supported, output);
}

}  // namespace detail

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2168AddItemActorToP2225(
    std::string_view body, std::string& output,
    const P2168ToP2225ItemBinding& binding) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
  detail::StartGameCursor cursor(body);
  detail::P2225ActorEnvelope actor;
  if (!detail::ReadP2225AddItemActorPrefix(body, cursor, actor)) return Status::Malformed;
  const auto metadata = detail::ReadP2168ActorMetadataForP2225(cursor);
  if (metadata != Status::Converted) return metadata;
  cursor.booleans(1);  // FromFishing.
  if (!cursor.finished()) return Status::Malformed;
  if (actor.item.item_id == 0 || actor.item.count == 0 ||
      binding.FindBackendItemId("minecraft:air") == actor.item.item_id) {
    return Status::Unsupported;
  }

  detail::P2168InventoryWriter writer;
  bool supported = true;
  writer.Append(body.substr(0, actor.item_offset));
  detail::AppendP2168InventoryItemForP2225(actor.item, writer, binding, supported);
  writer.Append(body.substr(actor.item_end));
  if (!supported) return Status::Unsupported;
  if (writer.too_large()) return Status::TooLarge;
  output = writer.Release();
  return Status::Converted;
}

[[nodiscard]] inline P2168InventoryStatus ConvertP2168InventoryContentToP2225(
    std::string_view body, std::string& output,
    const P2168ToP2225ItemBinding& binding) {
  using Status = P2168InventoryStatus;
  if (body.size() > kP2168InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2168InventoryWriter writer;
  bool supported = true;
  const auto status = detail::VisitP2225InventoryContent(
      cursor,
      [&](std::uint32_t window, std::uint32_t) {
        // Both native codecs widen the signed byte to VarUInt32.
        supported = window == detail::WidenP2225InventoryWindow(window);
        writer.Append(cursor.since(0));
        return Status::Converted;
      },
      [&](const P2225ItemInstanceNewView& item) {
        detail::AppendP2168InventoryItemForP2225(item, writer, binding, supported);
        return Status::Converted;
      },
      [&](const P2225FullContainerNameView& container) {
        supported = supported && container.name <= 66;
        writer.Append(container.raw_bytes);
        return Status::Converted;
      });
  if (status != Status::Converted) return status;
  return detail::FinishP2168Inventory(cursor, writer, supported, output);
}

[[nodiscard]] inline P2168InventoryStatus ConvertP2168InventorySlotToP2225(
    std::string_view body, std::string& output,
    const P2168ToP2225ItemBinding& binding) {
  using Status = P2168InventoryStatus;
  if (body.size() > kP2168InventoryBodyBudget) return Status::TooLarge;
  P2225InventorySlotView view;
  if (!ReadP2225InventorySlot(body, view)) return Status::Malformed;
  detail::P2168InventoryWriter writer;
  writer.Append(view.header_bytes);
  bool supported = !view.container || view.container->name <= 66;
  for (const auto& item : view.items()) {
    detail::AppendP2168InventoryItemForP2225(item, writer, binding, supported);
  }
  return detail::FinishP2168Inventory(writer, supported, output);
}

[[nodiscard]] inline P2168InventoryStatus ConvertP2168EmptyInventorySlotToP2225(
    std::string_view body, std::string& output) {
  using Status = P2168InventoryStatus;
  if (body.size() > kP2168InventoryBodyBudget) return Status::TooLarge;
  P2225InventorySlotView view;
  if (!ReadP2225InventorySlot(body, view)) return Status::Malformed;
  const auto items = view.items();
  if (view.container || items.size() != 1 ||
      !detail::IsCanonicalP2168EmptyInventoryItem(items.front())) {
    return Status::Unsupported;
  }
  std::string converted(body);
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline P2168InventoryStatus ConvertP2168MobEquipmentToP2225(
    std::string_view body, std::string& output,
    const P2168ToP2225ItemBinding& binding) {
  return detail::ConvertP2168EquipmentToP2225(
      body, output, binding, detail::P2225EquipmentLayout::HeldItem);
}

[[nodiscard]] inline P2168InventoryStatus ConvertP2168MobArmorEquipmentToP2225(
    std::string_view body, std::string& output,
    const P2168ToP2225ItemBinding& binding) {
  return detail::ConvertP2168EquipmentToP2225(
      body, output, binding, detail::P2225EquipmentLayout::Armor);
}

}  // namespace magicstar::packet_adapters
