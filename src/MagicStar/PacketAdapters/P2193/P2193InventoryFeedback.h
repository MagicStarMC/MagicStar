#ifndef MAGICSTAR_PACKET_ADAPTERS_P2193_INVENTORY_FEEDBACK_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2193_INVENTORY_FEEDBACK_H_

#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2193/P2193Inventory.h"
#include "MagicStar/PacketAdapters/P2225/P2225ContainerNameReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225InventoryTransactionReader.h"

namespace magicstar::packet_adapters {
namespace detail {

class P2193TransactionReplyWriter {
 public:
  explicit P2193TransactionReplyWriter(const P2193ItemBinding& binding) : binding_(binding) {}

  void Header(const P2225TransactionHeaderView& header) {
    // Native 2193 server replies use request zero. The populated replies are
    // Normal; a Mismatch carries no slot mutations.
    supported_ = header.request == 0 && !header.has_legacy && header.variant <= 1 &&
                 (header.variant == 0 || header.action_count_bytes == std::string_view("\0", 1));
    converted_.append(header.request_bytes);
    converted_.append(header.variant_bytes);
    converted_.append(header.action_count_bytes);
  }

  void Action(const P2225TransactionActionView& action) {
    if (!supported_) return;
    if ((action.source != 0 && action.source != 2 && action.source != 3 &&
         action.source != 99999) ||
        action.has_window != (action.source == 0 || action.source == 99999) ||
        action.has_flags != (action.source == 2)) {
      supported_ = false;
      return;
    }
    const auto old_item = WriteP2193ItemInstanceNew(action.old_item, binding_);
    const auto new_item = WriteP2193ItemInstanceNew(action.new_item, binding_);
    if (!old_item || !new_item) {
      supported_ = false;
      return;
    }
    converted_.append(action.source_bytes);
    converted_.append(action.window_bytes);
    converted_.append(action.flags_bytes);
    converted_.append(action.slot_bytes);
    converted_.append(*old_item);
    converted_.append(*new_item);
  }

  void UseItem(const P2225TransactionUseView&) {}
  void UseItemOnActor(const P2225TransactionUseView&) {}
  void ReleaseItem(const P2225TransactionUseView&) {}

  [[nodiscard]] P2193InventoryStatus Finish(std::string& output) {
    using Status = P2193InventoryStatus;
    if (!supported_) return Status::Unsupported;
    if (converted_.size() > kP2193EquipmentBodyBudget) return Status::TooLarge;
    output.swap(converted_);
    return Status::Converted;
  }

 private:
  const P2193ItemBinding& binding_;
  bool supported_ = false;
  std::string converted_;
};

inline P2193InventoryStatus ReadP2193EnchantOptions(P2225InventoryCursor& cursor) {
  using Status = P2193InventoryStatus;
  const auto options = cursor.var32();
  if (!cursor.countFits(options, 10)) return Status::Malformed;
  bool supported = true;
  for (std::uint32_t index = 0; index < options; ++index) {
    cursor.take(5);  // Cost and little-endian enchantment slot.
    for (unsigned group = 0; group < 3; ++group) {
      const auto count = cursor.var32();
      if (!cursor.countFits(count, 2)) return Status::Malformed;
      for (std::uint32_t enchantment = 0; enchantment < count; ++enchantment) {
        // The independent codecs agree on the single-byte enchantment IDs.
        supported &= cursor.byte() < 128;
        cursor.byte();  // Level.
      }
    }
    cursor.slice();  // Display name.
    cursor.var32();  // Authoritative recipe network ID.
  }
  if (!cursor.finished()) return Status::Malformed;
  return supported ? Status::Converted : Status::Unsupported;
}

inline P2193InventoryStatus ReadP2193ArmourDamage(P2225InventoryCursor& cursor) {
  using Status = P2193InventoryStatus;
  const auto count = cursor.var32();
  if (!cursor.countFits(count, 3)) return Status::Malformed;
  bool supported = true;
  for (std::uint32_t index = 0; index < count; ++index) {
    const auto slot = cursor.signed32();
    supported &= slot >= 0 && slot <= 4;
    cursor.take(2);
  }
  if (!cursor.finished()) return Status::Malformed;
  return supported ? Status::Converted : Status::Unsupported;
}

inline P2193InventoryStatus ReadP2193ContainerCleanup(P2225InventoryCursor& cursor) {
  using Status = P2193InventoryStatus;
  bool supported = true;
  if (!VisitP2225ContainerCleanup(cursor, [&](const P2225FullContainerNameView& container) {
        supported &= container.name <= 66;
      })) return Status::Malformed;
  return supported ? Status::Converted : Status::Unsupported;
}

}  // namespace detail

[[nodiscard]] inline P2193InventoryStatus ConvertP2225InventoryTransactionToP2193(
    std::string_view body, std::string& output, const P2193ItemBinding& binding) {
  using Status = P2193InventoryStatus;
  if (body.size() > kP2193EquipmentBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2193TransactionReplyWriter writer(binding);
  const auto parsed = detail::ReadP2225InventoryTransaction(cursor, writer);
  if (parsed == detail::P2225TransactionReadStatus::Malformed) return Status::Malformed;
  if (parsed == detail::P2225TransactionReadStatus::TooLarge) return Status::TooLarge;
  return writer.Finish(output);
}

[[nodiscard]] inline P2193InventoryStatus ConvertP2225BootstrapInventoryTransactionToP2193(
    std::string_view body, std::string& output) {
  using Status = P2193InventoryStatus;
  if (body.size() > kP2193EquipmentBodyBudget) return Status::TooLarge;
  // The native defaults carry no item, block, container, or request identity.
  if (body != std::string_view("\0\0\0\0", 4) && body != std::string_view("\0\0\1\0", 4))
    return Status::Unsupported;
  std::string converted(body);
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline bool IsP2193InventoryFeedbackPacket(std::uint32_t packet_id) {
  return packet_id == 146 || packet_id == 149 || packet_id == 317;
}

[[nodiscard]] inline P2193InventoryStatus ConvertP2225InventoryFeedbackToP2193(
    std::uint32_t packet_id, std::string_view body, std::string& output) {
  using Status = P2193InventoryStatus;
  if (body.size() > kP2193InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  Status status;
  switch (packet_id) {
    case 146:  // PlayerEnchantOptions
      status = detail::ReadP2193EnchantOptions(cursor);
      break;
    case 149:  // PlayerArmorDamage
      status = detail::ReadP2193ArmourDamage(cursor);
      break;
    case 317:  // ContainerRegistryCleanup
      status = detail::ReadP2193ContainerCleanup(cursor);
      break;
    default:
      return Status::Unsupported;
  }
  if (status != Status::Converted) return status;
  std::string converted(body);
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2193_INVENTORY_FEEDBACK_H_
