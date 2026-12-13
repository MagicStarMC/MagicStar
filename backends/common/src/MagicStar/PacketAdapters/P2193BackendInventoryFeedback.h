#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/P2193ItemToP2225.h"
#include "MagicStar/PacketAdapters/P2225InventoryTransactionReader.h"

namespace magicstar::packet_adapters {
namespace detail {

inline bool ReadP2193BackendTransactionUse(P2225InventoryCursor& cursor,
                                           std::uint32_t variant,
                                           P2225TransactionUseView& use) {
  if (variant == 2) return ReadP2225TransactionUse(cursor, variant, use);
  // The 2193 entity-use and release payloads precede the added hand fields.
  return ReadTransactionUsePrefix(cursor, variant, use) &&
         ReadTransactionItemAndVectors(cursor, variant, use);
}

class P2193BackendTransactionWriter {
 public:
  explicit P2193BackendTransactionWriter(const P2193ToP2225ItemBinding& binding)
      : binding_(binding) {}

  void Header(const P2225TransactionHeaderView& header) {
    // Native replies have no client request or legacy slot correlation.
    supported_ = header.request == 0 && !header.has_legacy &&
                 (header.variant == 0 ||
                  (header.variant == 1 && header.action_count_bytes == std::string_view("\0", 1)) ||
                  (header.variant == 4 && header.action_count_bytes == std::string_view("\1", 1)));
    release_ = header.variant == 4;
    converted_.append(header.request_bytes);
    converted_.append(header.variant_bytes);
    converted_.append(header.action_count_bytes);
  }

  void Action(const P2225TransactionActionView& action) {
    if (!supported_) return;
    if ((action.source != 0 && action.source != 2 && action.source != 3 && action.source != 99999) ||
        action.has_window != (action.source == 0 || action.source == 99999) ||
        action.has_flags != (action.source == 2)) {
      supported_ = false;
      return;
    }
    const auto old_item = WriteP2225ItemInstanceNewForClient(action.old_item, binding_);
    const auto new_item = WriteP2225ItemInstanceNewForClient(action.new_item, binding_);
    if (!old_item || !new_item) {
      supported_ = false;
      return;
    }
    if (release_ && action.source == 0 && action.window_bytes == std::string_view("\1\0", 2)) {
      std::size_t offset = 0;
      release_slot_ = wire::readVarUInt<std::uint32_t>(action.slot_bytes, offset);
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
  void ReleaseItem(const P2225TransactionUseView& use) {
    // A single player-inventory hotbar change identifies the observed main-hand consume reply.
    if (!supported_ || use.action != 1 || use.slot < 0 || use.slot > 8 ||
        release_slot_ != static_cast<std::uint32_t>(use.slot) || use.item.item_id == 0) {
      supported_ = false;
      return;
    }
    const auto item = WriteP2225ItemInstanceNewForClient(use.item, binding_);
    if (!item) {
      supported_ = false;
      return;
    }
    converted_.append(use.prefix_bytes);
    converted_.append(*item);
    converted_.append(use.vector_bytes);
    converted_.push_back('\0');
  }

  [[nodiscard]] P2193InventoryStatus Finish(std::string& output) {
    using Status = P2193InventoryStatus;
    if (!supported_) return Status::Unsupported;
    if (converted_.size() > kP2193EquipmentBodyBudget) return Status::TooLarge;
    output.swap(converted_);
    return Status::Converted;
  }

 private:
  const P2193ToP2225ItemBinding& binding_;
  bool supported_ = false;
  bool release_ = false;
  std::optional<std::uint32_t> release_slot_;
  std::string converted_;
};

}  // namespace detail

[[nodiscard]] inline P2193InventoryStatus ConvertP2193InventoryTransactionToP2225(
    std::string_view body, std::string& output, const P2193ToP2225ItemBinding& binding) {
  using Status = P2193InventoryStatus;
  using ReadStatus = detail::P2225TransactionReadStatus;
  if (body.size() > kP2193EquipmentBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2193BackendTransactionWriter writer(binding);
  const auto status = detail::ReadInventoryTransaction<detail::ReadP2193BackendTransactionUse>(cursor, writer);
  if (status == ReadStatus::Malformed) return Status::Malformed;
  if (status == ReadStatus::TooLarge) return Status::TooLarge;
  return writer.Finish(output);
}

[[nodiscard]] inline P2193InventoryStatus ValidateP2193RecipeUnlocksForP2225(std::string_view body) {
  using Status = P2193InventoryStatus;
  if (body.size() > kP2193InventoryBodyBudget) return Status::TooLarge;
  detail::PacketCursor cursor(body);
  const auto operation = cursor.little32();
  const auto recipes = cursor.count(cursor.var32(), 2);
  for (std::uint32_t index = 0; index < recipes && cursor.valid(); ++index) {
    const auto name = cursor.readString();
    if (name.empty() || name.find('\0') != std::string_view::npos) return Status::Malformed;
  }
  if (!cursor.finished()) return Status::Malformed;
  return operation <= 4 ? Status::Converted : Status::Unsupported;
}

}  // namespace magicstar::packet_adapters
