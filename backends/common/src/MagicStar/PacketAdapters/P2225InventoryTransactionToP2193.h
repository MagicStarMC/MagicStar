#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2193BlockProjectionToP2225.h"
#include "MagicStar/PacketAdapters/P2225InventoryTransactionReader.h"
#include "MagicStar/PacketAdapters/P2225ItemToP2193.h"

namespace magicstar::packet_adapters {

struct P2225ToP2193TransactionAccess {
  P2225ToP2193ItemAccess item;
  std::function<std::optional<std::uint32_t>(const std::array<std::int32_t, 3>&)> block;
};

namespace detail {

class P2225ToP2193TransactionWriter {
 public:
  using Status = P2193InventoryStatus;

  explicit P2225ToP2193TransactionWriter(const P2225ToP2193TransactionAccess& access)
      : access_(access) {}

  void Header(const P2225TransactionHeaderView& header) {
    Append({header.request_bytes, header.variant_bytes, header.action_count_bytes});
  }

  void Action(const P2225TransactionActionView& action) {
    if (status_ != Status::Converted) return;
    if ((action.source != 0 && action.source != 2 && action.source != 3 &&
         action.source != 99999) ||
        action.has_window != (action.source == 0 || action.source == 99999) ||
        action.has_flags != (action.source == 2)) {
      status_ = Status::Unsupported;
      return;
    }
    Append({action.source_bytes, action.window_bytes, action.flags_bytes, action.slot_bytes});
    AppendItem(action.old_item);
    AppendItem(action.new_item);
  }

  void UseItem(const P2225TransactionUseView& use) {
    if (status_ != Status::Converted) return;
    if (!ValidUse(use, 3) || use.hand > 1 || use.trigger > 2 ||
        (use.face > 5 && use.face != 255) || (use.block == 0 && use.action != 1)) {
      status_ = Status::Unsupported;
      return;
    }
    auto block = std::optional<std::uint32_t>{0};
    if (use.action != 1 || use.block != 0) {
      block = ResolveInteractionBlockNetworkId<
          ProjectP2193TerrainBlockToP2225, ProjectP2193ExactBlockNetworkIdToP2225>(
          use.block, access_.block ? access_.block(use.coordinates) : std::nullopt);
      if (!block || *block == 0) {
        status_ = Status::Unsupported;
        return;
      }
    }
    const char hand = static_cast<char>(use.hand);
    Append({use.prefix_bytes, std::string_view(&hand, 1)});
    AppendItem(use.item);
    std::string block_bytes;
    wire::appendVarUInt32(block_bytes, *block);
    Append({use.vector_bytes, block_bytes, use.prediction_bytes});
  }

  void UseItemOnActor(const P2225TransactionUseView& use) {
    if (status_ == Status::Converted && !use.runtime_nonzero) status_ = Status::Unsupported;
    AppendMainHandUse(use);
  }

  void ReleaseItem(const P2225TransactionUseView& use) {
    AppendMainHandUse(use);
  }

  [[nodiscard]] Status Finish(P2225TransactionReadStatus parsed, std::string& output) {
    if (parsed == P2225TransactionReadStatus::Malformed) return Status::Malformed;
    if (parsed == P2225TransactionReadStatus::TooLarge) return Status::TooLarge;
    if (status_ == Status::Converted) output.swap(converted_);
    return status_;
  }

 private:
  static bool ValidUse(const P2225TransactionUseView& use, std::int32_t max_action) {
    return use.slot >= 0 && use.slot <= 8 && use.action >= 0 && use.action <= max_action;
  }

  void AppendMainHandUse(const P2225TransactionUseView& use) {
    if (status_ != Status::Converted) return;
    if (!ValidUse(use, 1) || use.hand != 0) {
      status_ = Status::Unsupported;
      return;
    }
    Append({use.prefix_bytes});
    AppendItem(use.item);
    Append({use.vector_bytes});
  }

  void AppendItem(const P2225ItemInstanceNewView& item) {
    if (status_ != Status::Converted) return;
    const auto converted = WriteP2193ItemInstanceNewFromP2225(item, access_.item);
    if (converted) Append({*converted});
    else status_ = Status::Unsupported;
  }

  void Append(std::initializer_list<std::string_view> spans) {
    if (status_ != Status::Converted) return;
    for (const auto bytes : spans) {
      if (bytes.size() > kP2193EquipmentBodyBudget - converted_.size()) {
        status_ = Status::TooLarge;
        return;
      }
      converted_.append(bytes);
    }
  }

  const P2225ToP2193TransactionAccess& access_;
  std::string converted_;
  Status status_ = Status::Converted;
};

}  // namespace detail

[[nodiscard]] inline P2193InventoryStatus ConvertP2225InventoryTransactionToP2193(
    std::string_view body, std::string& output, const P2225ToP2193TransactionAccess& access) {
  if (body.size() > kP2193EquipmentBodyBudget) return P2193InventoryStatus::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2225ToP2193TransactionWriter writer(access);
  const auto parsed = detail::ReadP2225InventoryTransaction(cursor, writer);
  return writer.Finish(parsed, output);
}

[[nodiscard]] inline P2193InventoryStatus ConvertP2225ItemInteractionPrefixToP2193(
    std::string_view input, std::size_t& consumed, std::string& output,
    const P2225ToP2193TransactionAccess& access) {
  detail::P2225InventoryCursor cursor(input.substr(0, kP2193EquipmentBodyBudget));
  detail::P2225ToP2193TransactionWriter writer(access);
  const auto parsed = detail::ReadP2225ItemInteractionPrefix(cursor, writer);
  // A failed parse in a clipped window may need bytes beyond the prefix budget.
  if (parsed == detail::P2225TransactionReadStatus::Malformed &&
      input.size() > kP2193EquipmentBodyBudget)
    return P2193InventoryStatus::TooLarge;
  const auto status = writer.Finish(parsed, output);
  if (status == P2193InventoryStatus::Converted) consumed = cursor.offset();
  return status;
}

}  // namespace magicstar::packet_adapters
