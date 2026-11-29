#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_TRANSACTION_REPLY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_TRANSACTION_REPLY_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2168/P2168Inventory.h"
#include "MagicStar/PacketAdapters/P2225/P2225InventoryTransactionReader.h"

namespace magicstar::packet_adapters {

struct P2168BootstrapTransactionShape {
  std::uint32_t variant = 0;
  std::uint32_t actions = 0;
  std::uint32_t nonempty_items = 0;
};

namespace detail {

class P2168TransactionReplyWriter {
 public:
  explicit P2168TransactionReplyWriter(const P2168ItemBinding& binding)
      : binding_(&binding) {}
  explicit P2168TransactionReplyWriter(P2168BootstrapTransactionShape& shape)
      : bootstrap_(&shape) {}

  void Header(const P2225TransactionHeaderView& header) {
    if (bootstrap_) bootstrap_->variant = header.variant;
    if (header.has_legacy != (header.request < -1 && header.request % 2 == 0))
      supported_ = false;
    writer_.Append(header.request_bytes);
    writer_.Byte(1);
    writer_.Append(header.variant_bytes);
    writer_.Byte(1);
    writer_.Append(header.action_count_bytes);
  }
  void Action(const P2225TransactionActionView& action) {
    if (bootstrap_) ++bootstrap_->actions;
    if ((action.source != 0 && action.source != 2 && action.source != 3 &&
         action.source != 99999) ||
        action.has_window != (action.source == 0 || action.source == 99999) ||
        action.has_flags != (action.source == 2))
      supported_ = false;
    writer_.Append(action.source_bytes);
    writer_.Byte(1);
    writer_.Append(action.window_bytes);
    writer_.Byte(1);
    writer_.Append(action.flags_bytes);
    writer_.Append(action.slot_bytes);
    Item(action.old_item);
    Item(action.new_item);
  }
  void UseItem(const P2225TransactionUseView& use) {
    WriteUse(use, 3);
    if (use.trigger > 2 || (use.face > 5 && use.face != 255))
      supported_ = false;
    auto block = use.block == 0 ? std::optional<std::uint32_t>{0}
                                : ProjectP2225TerrainBlockToP2168(use.block);
    if (!block) supported_ = false;
    writer_.Var32(block.value_or(0));
    writer_.Append(use.prediction_bytes);
  }
  void UseItemOnActor(const P2225TransactionUseView& use) {
    if (!use.runtime_nonzero) supported_ = false;
    WriteUse(use, 1);
  }
  void ReleaseItem(const P2225TransactionUseView& use) { WriteUse(use, 1); }

  P2168InventoryStatus Finish(const P2225InventoryCursor& cursor,
                              std::string& output) {
    return FinishP2168Inventory(cursor, writer_, supported_, output);
  }

 private:
  void Item(const P2225ItemInstanceNewView& item) {
    if (bootstrap_) {
      // Air has no registry identity. Its full native representation matches 2168.
      if (IsP2168EmptyItemInstance(item)) {
        writer_.Append(item.raw_bytes);
      } else {
        ++bootstrap_->nonempty_items;
        supported_ = false;
      }
      return;
    }
    auto bytes = WriteP2168ItemInstanceNew(item, *binding_);
    if (bytes) {
      writer_.Append(*bytes);
    } else {
      supported_ = false;
    }
  }
  void WriteUse(const P2225TransactionUseView& use, std::int32_t maximum) {
    if (use.action < 0 || use.action > maximum || use.slot < 0 ||
        use.slot > 8 || use.hand != 0)
      supported_ = false;
    writer_.Append(use.prefix_bytes);
    Item(use.item);
    writer_.Append(use.vector_bytes);
  }
  const P2168ItemBinding* binding_ = nullptr;
  P2168BootstrapTransactionShape* bootstrap_ = nullptr;
  P2168InventoryWriter writer_;
  bool supported_ = true;
};

inline P2168InventoryStatus ConvertP2168TransactionReply(
    std::string_view body, std::string& output, P2168TransactionReplyWriter& visitor) {
  if (body.size() > kP2168InventoryBodyBudget)
    return P2168InventoryStatus::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  auto status = detail::ReadP2225InventoryTransaction(cursor, visitor);
  if (status == detail::P2225TransactionReadStatus::Malformed)
    return P2168InventoryStatus::Malformed;
  if (status == detail::P2225TransactionReadStatus::TooLarge)
    return P2168InventoryStatus::TooLarge;
  return visitor.Finish(cursor, output);
}

}  // namespace detail

[[nodiscard]] inline P2168InventoryStatus P2225InventoryTransactionToP2168(
    std::string_view body, std::string& output, const P2168ItemBinding& binding) {
  detail::P2168TransactionReplyWriter visitor(binding);
  return detail::ConvertP2168TransactionReply(body, output, visitor);
}

[[nodiscard]] inline P2168InventoryStatus P2225BootstrapInventoryTransactionToP2168(
    std::string_view body, std::string& output, P2168BootstrapTransactionShape& shape) {
  shape = {};
  detail::P2168TransactionReplyWriter visitor(shape);
  return detail::ConvertP2168TransactionReply(body, output, visitor);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_TRANSACTION_REPLY_H_
