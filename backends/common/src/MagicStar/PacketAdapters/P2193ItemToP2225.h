#pragma once

#include <bit>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2193Inventory.h"
#include "MagicStar/PacketAdapters/P2193ItemBlockToP2225.h"
#include "MagicStar/PacketAdapters/P2193ItemRegistryToP2225.h"

namespace magicstar::packet_adapters {
namespace detail {

[[nodiscard]] inline bool IsEmptyP2193ItemInstanceNew(const P2225ItemInstanceNewView& item) {
  return item.item_id == 0 && item.count == 0 && item.metadata == 0 &&
         !item.has_stack_network_id && item.block_network_id == 0 && item.user_data.empty();
}

[[nodiscard]] inline std::optional<std::string> WriteP2225ItemInstanceNewForClient(
    const P2225ItemInstanceNewView& item, const P2193ToP2225ItemBinding& binding) {
  if (IsEmptyP2193ItemInstanceNew(item)) return std::string(item.raw_bytes);
  if (item.item_id == 0) return std::nullopt;
  const auto item_id = binding.ToClientItemId(item.item_id);
  if (!item_id) return std::nullopt;
  const auto block_id =
      ProjectP2193ItemBlockToP2225(item.item_id, *item_id, item.metadata, item.block_network_id);
  if (!block_id) return std::nullopt;
  return WriteItemInstanceNewWithIds(item, *item_id, *block_id);
}

[[nodiscard]] inline P2193InventoryStatus ConvertP2193EquipmentForP2225Client(
    std::string_view body, std::string& output, const P2193ToP2225ItemBinding& binding,
    P2225EquipmentLayout layout) {
  using Status = P2193InventoryStatus;
  if (body.size() > kP2193InventoryBodyBudget) return Status::TooLarge;
  std::string converted;
  bool unsupported = false;
  const auto status = VisitP2225Equipment(
      body, layout,
      [&](std::string_view bytes) {
        converted.append(bytes);
        return Status::Converted;
      },
      [&](const P2225ItemInstanceNewView& item) {
        const auto encoded = WriteP2225ItemInstanceNewForClient(item, binding);
        if (encoded) converted.append(*encoded);
        else unsupported = true;
        return Status::Converted;
      });
  if (status != Status::Converted) return status;
  if (unsupported) return Status::Unsupported;
  if (converted.size() > kP2193InventoryBodyBudget) return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}

}  // namespace detail

[[nodiscard]] inline P2193InventoryStatus ConvertP2193ItemInstanceNewToP2225(
    std::string_view body, std::string& output, const P2193ToP2225ItemBinding& binding) {
  using Status = P2193InventoryStatus;
  if (body.size() > kP2193InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  P2225ItemInstanceNewView item;
  if (!ReadP2225ItemInstanceNew(cursor, item) || !cursor.finished()) return Status::Malformed;
  auto converted = detail::WriteP2225ItemInstanceNewForClient(item, binding);
  if (!converted) return Status::Unsupported;
  if (converted->size() > kP2193InventoryBodyBudget) return Status::TooLarge;
  output.swap(*converted);
  return Status::Converted;
}

[[nodiscard]] inline P2193InventoryStatus ConvertP2193MobEquipmentToP2225(
    std::string_view body, std::string& output, const P2193ToP2225ItemBinding& binding) {
  return detail::ConvertP2193EquipmentForP2225Client(
      body, output, binding, detail::P2225EquipmentLayout::HeldItem);
}

[[nodiscard]] inline P2193InventoryStatus ConvertP2193MobArmorEquipmentToP2225(
    std::string_view body, std::string& output, const P2193ToP2225ItemBinding& binding) {
  return detail::ConvertP2193EquipmentForP2225Client(
      body, output, binding, detail::P2225EquipmentLayout::Armor);
}

[[nodiscard]] inline P2193InventoryStatus ConvertP2193CompletedUsingItemToP2225(
    std::string_view body, std::string& output, const P2193ToP2225ItemBinding& binding) {
  using Status = P2193InventoryStatus;
  if (body.size() != 6) return Status::Malformed;
  detail::P2225InventoryCursor cursor(body);
  const auto item_id = std::bit_cast<std::int16_t>(detail::ReadP2225ItemFixed16(cursor));
  const auto method = std::bit_cast<std::int32_t>(wire::little32(cursor.take(4)));
  const auto mapped = binding.ToClientItemId(item_id);
  if (!mapped || method < -1 || method > 16) return Status::Unsupported;
  const auto target = static_cast<std::uint16_t>(*mapped);
  std::string converted(body);
  converted[0] = static_cast<char>(target & 0xffU);
  converted[1] = static_cast<char>(target >> 8);
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
