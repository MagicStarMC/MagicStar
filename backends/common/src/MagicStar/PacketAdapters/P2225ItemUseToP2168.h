#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2168BlockProjectionToP2225.h"
#include "MagicStar/PacketAdapters/P2168InventoryTransaction.h"
#include "MagicStar/PacketAdapters/P2225InventoryTransactionReader.h"
#include "MagicStar/PacketAdapters/P2225ItemToP2168.h"

namespace magicstar::packet_adapters {

using P2168LoadedBlockLookup =
    std::function<std::optional<std::uint32_t>(const std::array<std::int32_t, 3>&)>;

namespace detail {

struct P2225ItemUseForP2168 {
  static constexpr std::int32_t kClickBlock = 0;
  static constexpr std::int32_t kClickAir = 1;
  static constexpr std::int32_t kBreakBlock = 2;

  P2225TransactionHeaderView header;
  P2225TransactionUseView use;
  bool has_actions = false;

  void Header(const P2225TransactionHeaderView& fields) { header = fields; }
  void Action(const P2225TransactionActionView&) { has_actions = true; }
  void UseItem(const P2225TransactionUseView& fields) { use = fields; }
  void UseItemOnActor(const P2225TransactionUseView&) {}
  void ReleaseItem(const P2225TransactionUseView& fields) { use = fields; }

  [[nodiscard]] bool IsBreakBlock() const {
    return header.variant == 2 && use.action == kBreakBlock;
  }

  [[nodiscard]] bool TargetsBlock() const {
    return header.variant == 2 && (use.action == kClickBlock || use.action == kBreakBlock);
  }

  [[nodiscard]] bool Supported() const {
    if (header.request != 0 || header.has_legacy || has_actions ||
        use.hand != 0 || use.slot < 0 || use.slot > 8)
      return false;
    if (header.variant == 2) {
      if (TargetsBlock())
        return use.trigger == 1 && use.face <= 5 && use.block != 0;
      return use.action == kClickAir && use.trigger <= 2 && use.face == 255 && use.block == 0;
    }
    return header.variant == 4 && use.action == 0;
  }

  P2168InventoryStatus WriteUse(P2168InputWriter& writer, const P2225ToP2168ItemAccess& access,
                                const P2168LoadedBlockLookup& loaded_block) const {
    using Status = P2168InventoryStatus;
    const auto item = WriteP2168ItemInstanceNewFromP2225(use.item, access);
    if (!item) return Status::Unsupported;

    std::uint32_t block = 0;
    if (TargetsBlock()) {
      if (!loaded_block) return Status::Unsupported;
      const auto backend = loaded_block(use.coordinates);
      // The claim must identify the loaded state exactly, including for destruction.
      if (!backend || *backend == 0 || ProjectP2168ExactBlockNetworkIdToP2225(*backend) != use.block)
        return Status::Unsupported;
      block = *backend;
    }

    writer.Append(use.prefix_bytes);
    writer.Append(*item);
    writer.Append(use.vector_bytes);
    if (header.variant == 2) {
      writer.Var32(block);
      writer.Append(use.prediction_bytes);
    }
    return writer.too_large() ? Status::TooLarge : Status::Converted;
  }
};

inline P2168InventoryStatus CheckP2225ItemUseForP2168(
    P2225TransactionReadStatus parsed, const P2225InventoryCursor& cursor,
    const P2225ItemUseForP2168& operation) {
  using Status = P2168InventoryStatus;
  if (parsed == P2225TransactionReadStatus::Malformed) return Status::Malformed;
  if (parsed == P2225TransactionReadStatus::TooLarge ||
      cursor.offset() > kP2168TransactionBodyBudget)
    return Status::TooLarge;
  return operation.Supported() ? Status::Converted : Status::Unsupported;
}

inline P2168InventoryStatus ReadP2225ItemInteractionForP2168(
    std::string_view body, P2225ItemUseForP2168& operation, std::size_t& consumed) {
  P2225InventoryCursor cursor(body);
  const auto parsed = ReadP2225ItemInteractionPrefix(cursor, operation);
  const auto checked = CheckP2225ItemUseForP2168(parsed, cursor, operation);
  if (checked == P2168InventoryStatus::Converted) consumed = cursor.offset();
  return checked;
}

inline P2168InventoryStatus WriteP2168EmbeddedItemInteraction(
    const P2225ItemUseForP2168& operation, std::string& output, const P2225ToP2168ItemAccess& access,
    const P2168LoadedBlockLookup& loaded_block) {
  using Status = P2168InventoryStatus;
  P2168InputWriter writer;
  writer.Append(operation.header.request_bytes);
  // The 2168 embedded descriptor wraps the action list in two optionals.
  writer.Byte(1);
  writer.Byte(0);
  const auto written = operation.WriteUse(writer, access, loaded_block);
  if (written != Status::Converted) return written;
  output = writer.Release();
  return Status::Converted;
}

}  // namespace detail

[[nodiscard]] inline P2168InventoryStatus ConvertP2225InventoryTransactionToP2168(
    std::string_view body, std::string& output, const P2225ToP2168ItemAccess& access,
    const P2168LoadedBlockLookup& loaded_block = {}) {
  using Status = P2168InventoryStatus;
  if (body.size() > kP2168TransactionBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2225ItemUseForP2168 operation;
  const auto parsed = detail::ReadP2225InventoryTransaction(cursor, operation);
  const auto checked = detail::CheckP2225ItemUseForP2168(parsed, cursor, operation);
  if (checked != Status::Converted) return checked;
  if (operation.IsBreakBlock()) return Status::Unsupported;

  detail::P2168InputWriter writer;
  writer.Append(operation.header.request_bytes);
  writer.Byte(1);  // Standalone transaction type is present.
  writer.Append(operation.header.variant_bytes);
  writer.Byte(1);  // The standalone actions list is present even when empty.
  writer.Append(operation.header.action_count_bytes);
  const auto written = operation.WriteUse(writer, access, loaded_block);
  if (written != Status::Converted) return written;
  output = writer.Release();
  return Status::Converted;
}

[[nodiscard]] inline P2168InventoryStatus ConvertP2225ItemInteractionPrefixToP2168(
    std::string_view body, std::size_t& consumed, std::string& output,
    const P2225ToP2168ItemAccess& access, const P2168LoadedBlockLookup& loaded_block = {}) {
  using Status = P2168InventoryStatus;
  detail::P2225ItemUseForP2168 operation;
  std::size_t prefix_size = 0;
  const auto checked = detail::ReadP2225ItemInteractionForP2168(body, operation, prefix_size);
  if (checked != Status::Converted) return checked;
  if (operation.IsBreakBlock()) return Status::Unsupported;
  const auto written = detail::WriteP2168EmbeddedItemInteraction(operation, output, access, loaded_block);
  if (written != Status::Converted) return written;
  consumed = prefix_size;
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
