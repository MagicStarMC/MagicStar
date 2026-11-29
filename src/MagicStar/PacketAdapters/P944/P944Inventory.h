#ifndef MAGICSTAR_PACKET_ADAPTERS_P944_INVENTORY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P944_INVENTORY_H_

#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"
#include "MagicStar/PacketAdapters/P944/P944Item.h"

namespace magicstar::packet_adapters {

using P944InventoryStatus = P2225InventoryConversionStatus;

namespace detail {

inline void WriteP944Signed(P2225InventoryWriter& writer, std::int32_t value) {
  const auto bits = std::bit_cast<std::uint32_t>(value);
  writer.var32((bits << 1) ^ (0U - (bits >> 31)));
}

inline void WriteP944BoundInstance(P2225InventoryWriter& writer,
                                    const P2225ItemInstanceNewView& item,
                                    const P944ItemBinding* binding) {
  const auto encoded = WriteP944ItemInstance(item, binding);
  if (encoded) writer.append(*encoded);
  else writer.unsupported();
}

inline bool ConvertP944InventoryItem(P2225InventoryCursor& cursor,
                                      P2225InventoryWriter& writer,
                                      const P944ItemBinding* binding) {
  P2225ItemInstanceNewView item;
  if (!ReadP2225ItemInstanceNew(cursor, item)) return false;
  WriteP944BoundInstance(writer, item, binding);
  return true;
}

inline bool CopyP944Container(P2225InventoryCursor& cursor,
                               P2225InventoryWriter& writer, Legacy924Or944 target) {
  const auto start = cursor.offset();
  if (cursor.byte() > (target == Legacy924Or944::P924 ? 63 : 66)) writer.unsupported();
  if (cursor.boolean()) cursor.take(4);
  writer.append(cursor.since(start));
  return cursor.valid();
}

inline bool CopyP944RuntimeId(std::string_view body, P2225InventoryCursor& cursor,
                               P2225InventoryWriter& writer) {
  std::size_t offset = cursor.offset();
  if (!wire::readVarUInt<std::uint64_t>(body, offset)) return false;
  writer.append(cursor.take(offset - cursor.offset()));
  return cursor.valid();
}

class P944TransactionWriter {
 public:
  P944TransactionWriter(const P944ItemBinding* binding, Legacy924Or944 target) : binding_(binding), target_(target) {}

  void Header(const P2225TransactionHeaderView& header) {
    if (header.has_legacy != (header.request < -1 && header.request % 2 == 0)) writer_.unsupported();
    WriteP944Signed(writer_, header.request);
    P2225InventoryCursor cursor(header.request_bytes);
    cursor.signed32();
    cursor.boolean();
    const auto start = cursor.offset();
    if (header.has_legacy) {
      const auto count = cursor.var32();
      for (std::uint32_t index = 0; index < count && cursor.valid(); ++index) {
        cursor.byte();
        if (cursor.slice().size() > 89) writer_.unsupported();
      }
    }
    writer_.append(cursor.since(start));
    writer_.append(header.variant_bytes);
    writer_.append(header.action_count_bytes);
  }

  void Action(const P2225TransactionActionView& action) {
    if ((action.source != 0 && action.source != 2 && action.source != 3 && action.source != 99999) ||
        action.has_window != (action.source == 0 || action.source == 99999) ||
        action.has_flags != (action.source == 2)) writer_.unsupported();
    writer_.append(action.source_bytes);
    if (action.has_window) {
      const auto window = std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(action.window_bytes.back()));
      WriteP944Signed(writer_, window);
    }
    if (action.has_flags) {
      P2225InventoryCursor flags(action.flags_bytes.substr(1));
      if (flags.var32() > 2) writer_.unsupported();
      writer_.append(action.flags_bytes.substr(1));
    }
    writer_.append(action.slot_bytes);
    WriteP944BoundInstance(writer_, action.old_item, binding_);
    WriteP944BoundInstance(writer_, action.new_item, binding_);
  }

  void UseItem(const P2225TransactionUseView& use) {
    CheckUse(use, 3);
    if (use.trigger > 2 || (use.face > 5 && use.face != 255)) writer_.unsupported();
    P2225InventoryCursor cursor(use.prefix_bytes);
    cursor.signed32();
    cursor.byte();
    writer_.var32(static_cast<std::uint32_t>(use.action));
    writer_.var32(use.trigger);
    WriteP944Signed(writer_, cursor.signed32());
    const auto y = cursor.signed32();
    if (target_ == Legacy924Or944::P924) writer_.var32(std::bit_cast<std::uint32_t>(y));
    else WriteP944Signed(writer_, y);
    WriteP944Signed(writer_, cursor.signed32());
    WriteP944Signed(writer_, use.face == 255 ? -1 : use.face);
    WriteP944Signed(writer_, use.slot);
    WriteP944BoundInstance(writer_, use.item, binding_);
    writer_.append(use.vector_bytes);
    auto block = use.block == 0 ? std::optional<std::uint32_t>{0} : ProjectP2225BlockToP944(use.block);
    if (target_ == Legacy924Or944::P924) block = P924BlockId(block);
    if (!block) writer_.unsupported();
    writer_.var32(block.value_or(0));
    if (target_ == Legacy924Or944::P924) writer_.append(use.prediction_bytes.substr(0, 1));
    else writer_.append(use.prediction_bytes);
  }

  void UseItemOnActor(const P2225TransactionUseView& use) {
    CheckUse(use, 1);
    if (!use.runtime_nonzero) writer_.unsupported();
    std::size_t offset = 0;
    if (!wire::readVarUInt<std::uint64_t>(use.prefix_bytes, offset)) writer_.unsupported();
    writer_.append(use.prefix_bytes.substr(0, offset));
    WriteUseTail(use);
  }

  void ReleaseItem(const P2225TransactionUseView& use) {
    CheckUse(use, 1);
    WriteUseTail(use);
  }

  P944InventoryStatus Finish(const P2225InventoryCursor& cursor, std::string& output) {
    return writer_.finish(cursor, false, output);
  }

 private:
  void CheckUse(const P2225TransactionUseView& use, std::int32_t maximum) {
    if (use.action < 0 || use.action > maximum || use.slot < 0 || use.slot > 8 || use.hand != 0)
      writer_.unsupported();
  }
  void WriteUseTail(const P2225TransactionUseView& use) {
    writer_.var32(static_cast<std::uint32_t>(use.action));
    WriteP944Signed(writer_, use.slot);
    WriteP944BoundInstance(writer_, use.item, binding_);
    writer_.append(use.vector_bytes);
  }
  P2225InventoryWriter writer_;
  const P944ItemBinding* binding_;
  Legacy924Or944 target_;
};

}  // namespace detail

[[nodiscard]] inline P944InventoryStatus ConvertP2225InventoryContentToP944(
    std::string_view body, std::string& output, const P944ItemBinding* binding,
    Legacy924Or944 target = Legacy924Or944::P944) {
  using Status = P944InventoryStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2225InventoryWriter writer;
  cursor.var32();
  const auto count = cursor.var32();
  if (!cursor.countFits(count, 8)) return Status::Malformed;
  writer.append(cursor.since(0));
  for (std::uint32_t index = 0; index < count; ++index)
    if (!detail::ConvertP944InventoryItem(cursor, writer, binding)) return Status::Malformed;
  if (!detail::CopyP944Container(cursor, writer, target) ||
      !detail::ConvertP944InventoryItem(cursor, writer, binding)) return Status::Malformed;
  return writer.finish(cursor, false, output);
}

[[nodiscard]] inline P944InventoryStatus ConvertP2225InventorySlotToP944(
    std::string_view body, std::string& output, const P944ItemBinding* binding,
    Legacy924Or944 target = Legacy924Or944::P944) {
  using Status = P944InventoryStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2225InventoryWriter writer;
  const auto window = cursor.byte();
  writer.var32(window);
  writer.var32(cursor.var32());
  const auto has_container = cursor.boolean();
  if (has_container) {
    if (!detail::CopyP944Container(cursor, writer, target)) return Status::Malformed;
  } else if (window == 120) {
    // The paired native offhand update uses an unqualified container in 944.
    writer.zero();
    writer.zero();
  } else {
    writer.unsupported();
  }
  if (cursor.boolean()) {
    if (!detail::ConvertP944InventoryItem(cursor, writer, binding)) return Status::Malformed;
  } else {
    writer.zero();
  }
  if (!detail::ConvertP944InventoryItem(cursor, writer, binding)) return Status::Malformed;
  return writer.finish(cursor, false, output);
}

[[nodiscard]] inline P944InventoryStatus ConvertP2225EquipmentToP944(
    std::uint32_t packet_id, std::string_view body, std::string& output,
    const P944ItemBinding* binding) {
  using Status = P944InventoryStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  if (packet_id != 31 && packet_id != 32) return Status::Unsupported;
  detail::P2225InventoryCursor cursor(body);
  detail::P2225InventoryWriter writer;
  if (!detail::CopyP944RuntimeId(body, cursor, writer)) return Status::Malformed;
  for (unsigned index = 0; index < (packet_id == 31 ? 1U : 5U); ++index) {
    P2225ItemInstanceNewView item;
    if (!ReadP2225ItemInstanceNew(cursor, item)) return Status::Malformed;
    const auto encoded = detail::WriteP944ItemInstance(item, binding);
    if (encoded) writer.append(*encoded);
    else writer.unsupported();
  }
  if (packet_id == 31) writer.append(cursor.take(3));
  return writer.finish(cursor, false, output);
}

[[nodiscard]] inline P944InventoryStatus ConvertP2225InventoryTransactionToP944(
    std::string_view body, std::string& output, const P944ItemBinding* binding,
    Legacy924Or944 target = Legacy924Or944::P944) {
  using Status = P944InventoryStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P944TransactionWriter writer(binding, target);
  const auto status = detail::ReadP2225InventoryTransaction(cursor, writer);
  if (status == detail::P2225TransactionReadStatus::Malformed) return Status::Malformed;
  if (status == detail::P2225TransactionReadStatus::TooLarge) return Status::TooLarge;
  return writer.Finish(cursor, output);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P944_INVENTORY_H_
