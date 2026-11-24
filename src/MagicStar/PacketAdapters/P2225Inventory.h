#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_INVENTORY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_INVENTORY_H_

#include "MagicStar/PacketAdapters/P2225BlockProjection.h"
#include "MagicStar/PacketAdapters/p2225_inventory_content_reader.h"
#include "MagicStar/PacketAdapters/p2225_inventory_slot_reader.h"
#include "MagicStar/PacketAdapters/p2225_inventory_transaction_reader.h"
#include "MagicStar/PacketAdapters/p2225_item.h"

namespace magicstar::packet_adapters {

enum class P2225InventoryConversionStatus {
  Converted,
  Malformed,
  Unsupported,
  TooLarge
};
inline constexpr std::size_t kP2225InventoryBodyBudget = 8U * 1024U * 1024U;

namespace detail {
class P2225InventoryWriter {
 public:
  void append(std::string_view bytes) {
    if (too_large_) {
      return;
    }
    if (bytes.size() > kP2225InventoryBodyBudget - bytes_.size()) {
      too_large_ = true;
      return;
    }
    bytes_.append(bytes);
  }
  void zero() { append(std::string_view("\0", 1)); }
  void one() { append(std::string_view("\1", 1)); }
  void unsupported() { unsupported_ = true; }
  void var32(std::uint32_t value) {
    std::string encoded;
    wire::appendVarUInt32(encoded, value);
    append(encoded);
  }
  P2225InventoryConversionStatus finish(P2225InventoryCursor const& cursor,
                                        bool unsupported, std::string& output) {
    using Status = P2225InventoryConversionStatus;
    if (!cursor.finished()) {
      return Status::Malformed;
    }
    if (unsupported) {
      return Status::Unsupported;
    }
    return finish(output);
  }
  P2225InventoryConversionStatus finish(std::string& output) {
    using Status = P2225InventoryConversionStatus;
    if (unsupported_) {
      return Status::Unsupported;
    }
    if (too_large_) {
      return Status::TooLarge;
    }
    output.swap(bytes_);
    return Status::Converted;
  }

 private:
  std::string bytes_;
  bool too_large_ = false;
  bool unsupported_ = false;
};

inline void WriteP1001InventoryItem(const P2225ItemInstanceNewView& item,
                                    P2225InventoryWriter& writer) {
  writer.append(item.prefix_bytes);
  if (item.has_stack_network_id) {
    // The p1001 New grammar retains a zero tag before the signed network ID.
    writer.zero();
  }
  writer.append(item.stack_network_id_bytes);
  auto mapped = item.block_network_id == 0
                    ? std::optional<std::uint32_t>{0}
                    : projectP2225BlockNetworkIdToP1001(item.block_network_id);
  if (!mapped) {
    writer.unsupported();
  }
  writer.var32(mapped.value_or(0));
  writer.append(item.user_data_bytes);
}
inline bool copyP2225InventoryItem(P2225InventoryCursor& cursor,
                                   P2225InventoryWriter& writer) {
  P2225ItemInstanceNewView item;
  if (!ReadP2225ItemInstanceNew(cursor, item)) {
    return false;
  }
  WriteP1001InventoryItem(item, writer);
  return true;
}

inline bool copyP2225FullContainerName(P2225InventoryCursor& cursor,
                                       P2225InventoryWriter& writer,
                                       bool& unsupported) {
  auto start = cursor.offset();
  auto name = cursor.byte();
  if (cursor.boolean()) {
    (void)cursor.take(4);
  }
  if (!cursor.valid() || name > 70) {
    return false;
  }
  if (name > 66) {
    unsupported = true;
  }
  writer.append(cursor.since(start));
  return true;
}

class P1001TransactionWriter {
 public:
  void Header(const P2225TransactionHeaderView& header) {
    if (header.has_legacy != (header.request < -1 && header.request % 2 == 0))
      writer_.unsupported();
    writer_.append(header.request_bytes);
    writer_.one();
    writer_.append(header.variant_bytes);
    writer_.one();
    writer_.append(header.action_count_bytes);
  }
  void Action(const P2225TransactionActionView& action) {
    if ((action.source != 0 && action.source != 2 && action.source != 3 &&
         action.source != 99999) ||
        action.has_window != (action.source == 0 || action.source == 99999) ||
        action.has_flags != (action.source == 2))
      writer_.unsupported();
    writer_.append(action.source_bytes);
    writer_.one();
    writer_.append(action.window_bytes);
    writer_.one();
    writer_.append(action.flags_bytes);
    writer_.append(action.slot_bytes);
    WriteP1001InventoryItem(action.old_item, writer_);
    WriteP1001InventoryItem(action.new_item, writer_);
  }
  void UseItem(const P2225TransactionUseView& use) {
    WriteUse(use, 3);
    if (use.trigger > 2 || (use.face > 5 && use.face != 255))
      writer_.unsupported();
    auto block = use.block == 0 ? std::optional<std::uint32_t>{0}
                                : projectP2225TerrainBlockToP1001(use.block);
    if (!block) writer_.unsupported();
    writer_.var32(block.value_or(0));
    writer_.append(use.prediction_bytes);
  }
  void UseItemOnActor(const P2225TransactionUseView& use) {
    if (!use.runtime_nonzero) writer_.unsupported();
    WriteUse(use, 1);
  }
  void ReleaseItem(const P2225TransactionUseView& use) { WriteUse(use, 1); }

  P2225InventoryConversionStatus Finish(const P2225InventoryCursor& cursor,
                                        std::string& output) {
    return writer_.finish(cursor, false, output);
  }

 private:
  void WriteUse(const P2225TransactionUseView& use, std::int32_t maximum) {
    if (use.action < 0 || use.action > maximum || use.slot < 0 ||
        use.slot > 8 || use.hand != 0)
      writer_.unsupported();
    writer_.append(use.prefix_bytes);
    WriteP1001InventoryItem(use.item, writer_);
    writer_.append(use.vector_bytes);
  }
  P2225InventoryWriter writer_;
};
}  // namespace detail

[[nodiscard]] inline P2225InventoryConversionStatus
convertP2225MobEquipmentToP1001(std::string_view body, std::string& output) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) {
    return Status::TooLarge;
  }
  std::size_t offset = 0;
  if (!wire::readVarUInt<std::uint64_t>(body, offset)) {
    return Status::Malformed;
  }
  detail::P2225InventoryCursor cursor(body.substr(offset));
  detail::P2225InventoryWriter writer;
  writer.append(body.substr(0, offset));
  if (!detail::copyP2225InventoryItem(cursor, writer)) {
    return Status::Malformed;
  }
  writer.append(cursor.take(3));
  return writer.finish(cursor, false, output);
}

[[nodiscard]] inline P2225InventoryConversionStatus
convertP2225InventoryTransactionToP1001(std::string_view body,
                                        std::string& output) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) {
    return Status::TooLarge;
  }
  detail::P2225InventoryCursor cursor(body);
  detail::P1001TransactionWriter visitor;
  auto status = detail::ReadP2225InventoryTransaction(cursor, visitor);
  if (status == detail::P2225TransactionReadStatus::Malformed)
    return Status::Malformed;
  if (status == detail::P2225TransactionReadStatus::TooLarge)
    return Status::TooLarge;
  return visitor.Finish(cursor, output);
}

[[nodiscard]] inline P2225InventoryConversionStatus
convertP2225InventoryContentToP1001(std::string_view body,
                                    std::string& output) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) {
    return Status::TooLarge;
  }
  detail::P2225InventoryCursor cursor(body);
  detail::P2225InventoryWriter writer;
  const auto status = detail::VisitP2225InventoryContent(
      cursor,
      [&](std::uint32_t, std::uint32_t) {
        // 1001 preserves the full source window VarInt.
        writer.append(cursor.since(0));
        return Status::Converted;
      },
      [&](const P2225ItemInstanceNewView& item) {
        detail::WriteP1001InventoryItem(item, writer);
        return Status::Converted;
      },
      [&](std::uint8_t container, std::string_view bytes) {
        if (container > 70) return Status::Malformed;
        if (container > 66) writer.unsupported();
        writer.append(bytes);
        return Status::Converted;
      });
  if (status != Status::Converted) {
    return status;
  }
  return writer.finish(cursor, false, output);
}

[[nodiscard]] inline P2225InventoryConversionStatus
convertP2225InventorySlotToP1001(std::string_view body, std::string& output) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) {
    return Status::TooLarge;
  }
  P2225InventorySlotView slot;
  if (!ReadP2225InventorySlot(body, slot)) {
    return Status::Malformed;
  }
  const auto container = slot.container_id.value_or(0);
  if (container > 70) {
    return Status::Malformed;
  }
  if (container > 66) {
    return Status::Unsupported;
  }
  detail::P2225InventoryWriter writer;
  // Native Cereal writes this uint8 directly, including the None sentinel.
  // The legacy packet expects an unsigned varint for the same value.
  writer.var32(slot.window_id);
  writer.append(slot.header_bytes.substr(1));
  if (slot.storage_item) {
    detail::WriteP1001InventoryItem(*slot.storage_item, writer);
  }
  detail::WriteP1001InventoryItem(slot.item, writer);
  return writer.finish(output);
}

[[nodiscard]] inline P2225InventoryConversionStatus
convertP2225ItemStackResponseToP1001(std::string_view body,
                                     std::string& output) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) {
    return Status::TooLarge;
  }
  detail::P2225InventoryCursor cursor(body);
  detail::P2225InventoryWriter writer;
  auto responses = cursor.var32();
  if (!cursor.countFits(responses, 3)) {
    return Status::Malformed;
  }
  writer.append(cursor.since(0));
  bool unsupported = false;
  for (std::uint32_t response = 0; response < responses; ++response) {
    auto start = cursor.offset();
    auto status = cursor.byte();
    (void)cursor.signed32();
    writer.append(cursor.since(start));
    auto hasContainers = cursor.boolean();
    auto containers = hasContainers ? cursor.var32() : 0;
    if (status > 67 || !cursor.countFits(containers, 3)) {
      return Status::Malformed;
    }
    if (status == 0) {
      writer.var32(containers);
    } else if (containers != 0) {
      unsupported = true;
    }
    for (std::uint32_t container = 0; container < containers; ++container) {
      if (!detail::copyP2225FullContainerName(cursor, writer, unsupported)) {
        return Status::Malformed;
      }
      start = cursor.offset();
      auto slots = cursor.var32();
      if (!cursor.countFits(slots, 7)) {
        return Status::Malformed;
      }
      writer.append(cursor.since(start));
      for (std::uint32_t slot = 0; slot < slots; ++slot) {
        writer.append(cursor.take(3));
        auto hasStackId = cursor.boolean();
        start = cursor.offset();
        if (hasStackId) {
          (void)cursor.signed32();
          writer.append(cursor.since(start));
        } else {
          writer.zero();
        }
        start = cursor.offset();
        auto customName = cursor.slice();
        writer.append(cursor.since(start));
        auto hasFilteredName = cursor.boolean();
        if (hasFilteredName) {
          start = cursor.offset();
          auto filteredName = cursor.slice();
          // Legacy empty filtered names fall back to the custom name.
          if (filteredName.empty() && !customName.empty()) {
            unsupported = true;
          }
          writer.append(cursor.since(start));
        } else {
          writer.zero();
        }
        start = cursor.offset();
        auto durability = cursor.signed32();
        if (!cursor.valid() || durability < -32768 || durability > 32767) {
          return Status::Malformed;
        }
        writer.append(cursor.since(start));
      }
    }
  }
  return writer.finish(cursor, unsupported, output);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_INVENTORY_H_
