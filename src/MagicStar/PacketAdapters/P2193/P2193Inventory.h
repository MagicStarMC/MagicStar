#ifndef MAGICSTAR_PACKET_ADAPTERS_P2193_INVENTORY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2193_INVENTORY_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2193/P2193Item.h"
#include "MagicStar/PacketAdapters/P2225/P2225EquipmentReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225InventoryContentReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225InventorySlotReader.h"

namespace magicstar::packet_adapters {

enum class P2193InventoryStatus { Converted, Malformed, Unsupported, TooLarge };
inline constexpr std::size_t kP2193InventoryBodyBudget = 8 * 1024 * 1024;
inline constexpr std::size_t kP2193EquipmentBodyBudget = 64 * 1024;

[[nodiscard]] inline P2193InventoryStatus ConvertP2225ItemTransportBodyToP2193(
    std::uint32_t packet_id, std::string_view body, std::string& output,
    const P2193ItemBinding& binding, std::uint64_t recipient = 0) {
  using Status = P2193InventoryStatus;
  if (body.size() > kP2193InventoryBodyBudget) return Status::TooLarge;
  std::string converted;
  const auto append = [&](std::string_view bytes) {
    if (bytes.size() > kP2193InventoryBodyBudget - converted.size()) return false;
    converted.append(bytes);
    return true;
  };
  const auto append_item = [&](const P2225ItemInstanceNewView& item) {
    const auto encoded = detail::WriteP2193ItemInstanceNew(item, binding);
    if (!encoded) return Status::Unsupported;
    return append(*encoded) ? Status::Converted : Status::TooLarge;
  };
  switch (packet_id) {
    case 31:  // MobEquipment
    case 32: {  // MobArmorEquipment
      using Layout = detail::P2225EquipmentLayout;
      const auto remote = detail::IsRemoteEquipment(body, recipient);
      const auto status = detail::VisitP2225Equipment(
          body, packet_id == 31 ? Layout::HeldItem : Layout::Armor,
          [&](std::string_view bytes) {
            return append(bytes) ? Status::Converted : Status::TooLarge;
          },
          [&](const P2225ItemInstanceNewView& item) {
            const auto result = append_item(item);
            if (result != Status::Unsupported || !remote || !item.item_id) return result;
            return append(kEmptyNetworkItem) ? Status::Converted : Status::TooLarge;
          });
      if (status != Status::Converted) return status;
      break;
    }
    case 49: {  // InventoryContent
      detail::P2225InventoryCursor cursor(body);
      const auto status = detail::VisitP2225InventoryContent(
          cursor,
          [&](std::uint32_t window, std::uint32_t count) {
            if (window > 255 && window < 0xffffff80U) return Status::Unsupported;
            wire::appendVarUInt32(converted, detail::WidenP2225InventoryWindow(window));
            wire::appendVarUInt32(converted, count);
            return Status::Converted;
          },
          append_item,
          [&](const P2225FullContainerNameView& container) {
            if (container.name > 66) return Status::Unsupported;
            return append(container.raw_bytes) ? Status::Converted : Status::TooLarge;
          });
      if (status != Status::Converted) return status;
      if (!cursor.finished()) return Status::Malformed;
      break;
    }
    case 50: {  // InventorySlot
      P2225InventorySlotView view;
      if (!ReadP2225InventorySlot(body, view)) return Status::Malformed;
      if (view.container && view.container->name > 66) return Status::Unsupported;
      converted.assign(view.header_bytes);
      for (const auto& item : view.items()) {
        const auto status = append_item(item);
        if (status != Status::Converted) return status;
      }
      break;
    }
    default:
      return Status::Unsupported;
  }
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline P2193InventoryStatus ConvertP2193EquipmentBodyToP2225(
    std::string_view body, std::string& output, std::uint64_t player_runtime_id,
    const P2193ItemBinding& binding, P2193NumericItemResolver resolve) {
  using Status = P2193InventoryStatus;
  if (body.size() > kP2193EquipmentBodyBudget) return Status::TooLarge;
  std::size_t runtime_end = 0;
  const auto runtime_id = wire::readVarUInt<std::uint64_t>(body, runtime_end);
  if (!runtime_id) return Status::Malformed;
  detail::P2225InventoryCursor cursor(body.substr(runtime_end));
  P2225ItemInstanceNewView item;
  if (!ReadP2225ItemInstanceNew(cursor, item)) return Status::Malformed;
  const auto slots = cursor.take(3);
  if (!cursor.finished()) return Status::Malformed;
  if (*runtime_id != player_runtime_id) return Status::Unsupported;
  auto encoded = detail::WriteP2225ItemInstanceNewFromP2193(item, binding, resolve);
  if (!encoded) return Status::Unsupported;
  if (encoded->size() > kP2193EquipmentBodyBudget - runtime_end - slots.size())
    return Status::TooLarge;
  std::string converted(body.substr(0, runtime_end));
  converted.append(*encoded);
  converted.append(slots);
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
#endif  // MAGICSTAR_PACKET_ADAPTERS_P2193_INVENTORY_H_
