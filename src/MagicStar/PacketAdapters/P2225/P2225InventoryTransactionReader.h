#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_INVENTORY_TRANSACTION_READER_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_INVENTORY_TRANSACTION_READER_H_

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

namespace magicstar::packet_adapters::detail {

enum class P2225TransactionReadStatus { Parsed, Malformed, TooLarge };

struct P2225TransactionHeaderView {
  std::int32_t request = 0;
  bool has_legacy = false;
  std::uint32_t variant = 0;
  std::string_view request_bytes;
  std::string_view legacy_slots;
  std::string_view variant_bytes;
  std::string_view action_count_bytes;
};

struct P2225TransactionActionView {
  std::uint32_t source = 0;
  bool has_window = false;
  bool has_flags = false;
  std::string_view source_bytes;
  std::string_view window_bytes;
  std::string_view flags_bytes;
  std::string_view slot_bytes;
  P2225ItemInstanceNewView old_item;
  P2225ItemInstanceNewView new_item;
};

struct P2225TransactionUseView {
  bool runtime_nonzero = false;
  std::int32_t action = 0;
  std::uint8_t trigger = 0;
  std::array<std::int32_t, 3> coordinates{};
  std::uint8_t face = 0;
  std::size_t face_offset = 0;
  std::int32_t slot = 0;
  std::uint8_t hand = 0;
  std::uint32_t block = 0;
  std::string_view prefix_bytes;
  P2225ItemInstanceNewView item;
  std::string_view vector_bytes;
  std::string_view prediction_bytes;

  [[nodiscard]] bool hasValidSlot() const {
    return (slot >= 0 && slot <= 8) || (slot == -1 && item.raw_bytes == kEmptyNetworkItem);
  }

  [[nodiscard]] bool fitsLegacyMainHand(std::int32_t maxAction) const {
    // An older writer cannot reinterpret an offhand stack as a hotbar item.
    return hand == 0 && action >= 0 && action <= maxAction && hasValidSlot();
  }
};

inline bool ReadTransactionUsePrefix(P2225InventoryCursor& cursor,
                                     std::uint32_t variant,
                                     P2225TransactionUseView& use) {
  auto start = cursor.offset();
  if (variant == 3) {
    // Preserve the existing 1001 reader's nonminimal runtime-ID acceptance.
    for (unsigned index = 0; index < 10; ++index) {
      auto byte = cursor.byte();
      if (!cursor.valid() || (index == 9 && byte > 1)) return false;
      use.runtime_nonzero |= (byte & 0x7fU) != 0;
      if ((byte & 0x80U) == 0) break;
    }
  }
  use.action = cursor.signed32();
  if (variant == 2) {
    use.trigger = cursor.byte();
    for (auto& axis : use.coordinates) axis = cursor.signed32();
    use.face_offset = cursor.offset() - start;
    use.face = cursor.byte();
  }
  use.slot = cursor.signed32();
  use.prefix_bytes = cursor.since(start);
  return cursor.valid();
}

inline bool ReadTransactionItemAndVectors(P2225InventoryCursor& cursor,
                                          std::uint32_t variant,
                                          P2225TransactionUseView& use) {
  if (!ReadP2225ItemInstanceNew(cursor, use.item)) return false;
  const auto start = cursor.offset();
  for (unsigned index = 0; index < (variant == 4 ? 3U : 6U); ++index) {
    auto bytes = cursor.take(4);
    if (bytes.size() != 4 ||
        !std::isfinite(std::bit_cast<float>(wire::little32(bytes))))
      return false;
  }
  use.vector_bytes = cursor.since(start);
  return true;
}

inline bool ReadTransactionUsePrediction(P2225InventoryCursor& cursor,
                                         P2225TransactionUseView& use) {
  use.block = cursor.var32();
  const auto start = cursor.offset();
  if (cursor.byte() > 1 || cursor.byte() > 1) return false;
  use.prediction_bytes = cursor.since(start);
  return cursor.valid();
}

inline bool ReadP2225TransactionUse(P2225InventoryCursor& cursor,
                                    std::uint32_t variant,
                                    P2225TransactionUseView& use) {
  if (!ReadTransactionUsePrefix(cursor, variant, use)) return false;
  if (variant != 4) use.hand = cursor.byte();
  if (!ReadTransactionItemAndVectors(cursor, variant, use)) return false;
  if (variant == 4) {
    use.hand = cursor.byte();
  } else if (variant == 2) {
    return ReadTransactionUsePrediction(cursor, use);
  }
  return cursor.valid();
}

inline bool ReadTransactionLegacySlots(P2225InventoryCursor& cursor,
                                       P2225TransactionHeaderView& header) {
  const auto start = cursor.offset();
  header.request = cursor.signed32();
  header.has_legacy = cursor.boolean();
  const auto slots_start = cursor.offset();
  if (header.has_legacy) {
    auto count = cursor.var32();
    if (!cursor.countFits(count, 2)) return false;
    for (std::uint32_t index = 0; index < count; ++index) {
      cursor.byte();
      cursor.slice();
    }
  }
  header.request_bytes = cursor.since(start);
  header.legacy_slots = cursor.since(slots_start);
  return cursor.valid();
}

inline bool ReadTransactionAction(P2225InventoryCursor& cursor,
                                   P2225TransactionActionView& action) {
  auto start = cursor.offset();
  action.source = cursor.var32();
  action.source_bytes = cursor.since(start);
  start = cursor.offset();
  action.has_window = cursor.boolean();
  if (action.has_window) cursor.byte();
  action.window_bytes = cursor.since(start);
  start = cursor.offset();
  action.has_flags = cursor.boolean();
  if (action.has_flags) cursor.var32();
  action.flags_bytes = cursor.since(start);
  start = cursor.offset();
  cursor.var32();
  action.slot_bytes = cursor.since(start);
  return ReadP2225ItemInstanceNew(cursor, action.old_item) &&
         ReadP2225ItemInstanceNew(cursor, action.new_item);
}

// Visitors consume borrowed fields immediately; no source buffer is copied.
// Semantic target support belongs to each concrete writer, so parsing continues
// after an unsupported field or an exhausted output budget.
template <typename Visitor>
P2225TransactionReadStatus ReadP2225TransactionFields(
    P2225InventoryCursor& cursor, P2225TransactionHeaderView& header, Visitor& visitor) {
  using Status = P2225TransactionReadStatus;
  const auto start = cursor.offset();
  auto actions = cursor.var32();
  if (actions > 512) return Status::TooLarge;
  if (!cursor.countFits(actions, 20)) return Status::Malformed;
  header.action_count_bytes = cursor.since(start);
  visitor.Header(header);
  for (std::uint32_t index = 0; index < actions; ++index) {
    P2225TransactionActionView action;
    if (!ReadTransactionAction(cursor, action)) return Status::Malformed;
    visitor.Action(action);
  }
  if (header.variant >= 2) {
    P2225TransactionUseView use;
    if (!ReadP2225TransactionUse(cursor, header.variant, use))
      return Status::Malformed;
    if (header.variant == 2) visitor.UseItem(use);
    if (header.variant == 3) visitor.UseItemOnActor(use);
    if (header.variant == 4) visitor.ReleaseItem(use);
  }
  return Status::Parsed;
}

template <typename Visitor>
P2225TransactionReadStatus ReadP2225InventoryTransaction(
    P2225InventoryCursor& cursor, Visitor& visitor) {
  using Status = P2225TransactionReadStatus;
  P2225TransactionHeaderView header;
  if (!ReadTransactionLegacySlots(cursor, header)) return Status::Malformed;
  const auto start = cursor.offset();
  header.variant = cursor.var32();
  if (!cursor.valid() || header.variant > 4) return Status::Malformed;
  header.variant_bytes = cursor.since(start);
  const auto status = ReadP2225TransactionFields(cursor, header, visitor);
  return status == Status::Parsed && !cursor.finished() ? Status::Malformed : status;
}

template <typename Visitor>
P2225TransactionReadStatus ReadP2225ItemInteractionPrefix(
    P2225InventoryCursor& cursor, Visitor& visitor) {
  P2225TransactionHeaderView header;
  if (!ReadTransactionLegacySlots(cursor, header)) return P2225TransactionReadStatus::Malformed;
  // PlayerAuthInput embeds ItemUse without the standalone variant discriminator.
  header.variant = 2;
  return ReadP2225TransactionFields(cursor, header, visitor);
}

}  // namespace magicstar::packet_adapters::detail

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_INVENTORY_TRANSACTION_READER_H_
