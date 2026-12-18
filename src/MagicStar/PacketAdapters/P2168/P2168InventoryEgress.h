#pragma once

#include "MagicStar/PacketAdapters/P2168/P2168Inventory.h"
#include "MagicStar/PacketAdapters/P2168/P2168TransactionReply.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters {

[[nodiscard]] inline P2168InventoryStatus ConvertP2168BoundInventory(
    std::uint32_t packet_id, std::string_view body, std::string& output,
    const P2168ItemBinding& binding) {
  switch (packet_id) {
    case 30:  // InventoryTransaction
      return P2225InventoryTransactionToP2168(body, output, binding);
    case 49:  // InventoryContent
      return P2225InventoryContentToP2168(body, output, binding);
    case 50:  // InventorySlot
      return P2225InventorySlotToP2168(body, output, binding);
    case 148:  // ItemStackResponse
      return P2225ItemStackResponseToP2168(body, output);
    default:
      return P2168InventoryStatus::Unsupported;
  }
}

[[nodiscard]] inline P2168InventoryStatus ConvertP2168BootstrapInventory(
    std::uint32_t packet_id, std::string_view body, std::string& output) {
  switch (packet_id) {
    case 30: {  // InventoryTransaction
      P2168BootstrapTransactionShape shape;
      return P2225BootstrapInventoryTransactionToP2168(body, output, shape);
    }
    case 50:  // InventorySlot
      return P2225EmptyInventorySlotToP2168(body, output);
    case 148:  // ItemStackResponse
      return P2225ItemStackResponseToP2168(body, output);
    default:
      return P2168InventoryStatus::Unsupported;
  }
}

}  // namespace magicstar::packet_adapters
