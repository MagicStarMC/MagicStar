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

inline std::uint8_t P944ContainerLimit(Legacy924Or944 target, int protocol) {
  if (protocol <= 686) return 62;
  return protocol < 776 || target == Legacy924Or944::P924 ? 63 : 66;
}

inline void WriteP944InventoryContainer(P2225InventoryWriter& writer,
                                        const P2225FullContainerNameView& container,
                                        Legacy924Or944 target, int protocol,
                                        std::optional<std::uint32_t> content_count) {
  constexpr std::uint8_t dynamic_container = 63;
  if (container.name > P944ContainerLimit(target, protocol)) writer.unsupported();
  if (protocol <= 686) {
    if (container.dynamic_id) writer.unsupported();
    return;
  }
  if (protocol == 712) {
    if (container.name == dynamic_container && container.dynamic_id.value_or(0) == 0)
      writer.unsupported();
    writer.var32(container.dynamic_id.value_or(0));
    return;
  }
  writer.append(container.raw_bytes);
  if (protocol == 729) {
    const bool dynamic = container.name == dynamic_container || container.dynamic_id.has_value();
    // The snapshot is the full container. A slot delta does not carry its capacity.
    if (dynamic && (!container.dynamic_id || !content_count)) writer.unsupported();
    writer.var32(dynamic ? content_count.value_or(0) : 0);
  }
}

inline bool ConvertP944InventoryStorage(P2225InventoryCursor& cursor,
                                         P2225InventoryWriter& writer,
                                         const P944ItemBinding* binding, int protocol) {
  P2225ItemInstanceNewView item;
  if (!ReadP2225ItemInstanceNew(cursor, item)) return false;
  if (protocol >= 748) WriteP944BoundInstance(writer, item, binding);
  else if (item.item_id == 0 && !IsP944EmptyItem(item)) return false;
  return true;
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
    const auto project = SelectLegacyBlockProjector(binding_ ? binding_->protocol() :
        target_ == Legacy924Or944::P924 ? 924 : 944);
    const auto block = use.block == 0 ? std::optional<std::uint32_t>{0} : project(use.block);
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
    Legacy924Or944 target = Legacy924Or944::P944, int protocol = 944) {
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
  const auto container = detail::ReadP2225FullContainerName(cursor);
  if (!container) return Status::Malformed;
  detail::WriteP944InventoryContainer(writer, *container, target, protocol, count);
  if (!detail::ConvertP944InventoryStorage(cursor, writer, binding, protocol)) return Status::Malformed;
  return writer.finish(cursor, false, output);
}

[[nodiscard]] inline P944InventoryStatus ConvertP2225InventorySlotToP944(
    std::string_view body, std::string& output, const P944ItemBinding* binding,
    Legacy924Or944 target = Legacy924Or944::P944, int protocol = 944) {
  using Status = P944InventoryStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2225InventoryWriter writer;
  const auto window = cursor.byte();
  writer.var32(window);
  writer.var32(cursor.var32());
  const auto has_container = cursor.boolean();
  const auto container = has_container ? detail::ReadP2225FullContainerName(cursor) : std::nullopt;
  if (has_container && !container) return Status::Malformed;
  const auto has_storage = cursor.boolean();
  if (container) {
    detail::WriteP944InventoryContainer(writer, *container, target, protocol, std::nullopt);
  } else if (protocol <= 712 || window == 120 || (protocol == 898 && window <= 100 && !has_storage)) {
    // For ordinary windows 898 requires the same unqualified name as InventoryContent.
    // BDS omits it on horse equipment deltas. The window and slot still identify the item.
    detail::WriteP944InventoryContainer(writer, {0, std::nullopt, {"\0\0", 2}},
                                        target, protocol, std::nullopt);
  } else if (cursor.valid()) {
    writer.unsupported();
  }
  if (has_storage) {
    if (!detail::ConvertP944InventoryStorage(cursor, writer, binding, protocol)) return Status::Malformed;
  } else if (protocol >= 748) {
    writer.zero();
  }
  if (!detail::ConvertP944InventoryItem(cursor, writer, binding)) return Status::Malformed;
  return writer.finish(cursor, false, output);
}

[[nodiscard]] inline P944InventoryStatus ConvertP2225EquipmentToP944(
    std::uint32_t packet_id, std::string_view body, std::string& output,
    const P944ItemBinding* binding, int protocol = 944) {
  using Status = P944InventoryStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  if (packet_id != 31 && packet_id != 32) return Status::Unsupported;
  detail::P2225InventoryCursor cursor(body);
  detail::P2225InventoryWriter writer;
  if (!detail::CopyP944RuntimeId(body, cursor, writer)) return Status::Malformed;
  for (unsigned index = 0; index < (packet_id == 31 ? 1U : 5U); ++index) {
    P2225ItemInstanceNewView item;
    if (!ReadP2225ItemInstanceNew(cursor, item)) return Status::Malformed;
    if (index == 4 && protocol <= 686) {
      if (item.item_id == 0 && !detail::IsP944EmptyItem(item)) return Status::Malformed;
      continue;
    }
    detail::WriteP944BoundInstance(writer, item, binding);
  }
  if (packet_id == 31) writer.append(cursor.take(3));
  return writer.finish(cursor, false, output);
}

[[nodiscard]] inline P944InventoryStatus ConvertP2225ItemStackResponseToEarlyP121(
    int protocol, std::string_view body, std::string& output) {
  using Status = P944InventoryStatus;
  using Read = detail::P2225StackResponseRead;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryWriter writer;
  struct Visitor {
    detail::P2225InventoryWriter& writer;
    int protocol;

    static Read CheckStatus(std::uint8_t status) {
      return status <= 67 ? Read::Valid : Read::Malformed;
    }
    Read CheckContainer(std::uint8_t container) const {
      if (container > 70) return Read::Malformed;
      return container <= detail::P944ContainerLimit(Legacy924Or944::P924, protocol)
          ? Read::Valid : Read::Unsupported;
    }
    void BeginBatch(std::uint32_t count) const { writer.var32(count); }
    void Response(std::string_view header, std::optional<std::uint32_t> container_count) const {
      const auto count = container_count.value_or(0);
      if (header.front() == '\0') {
        writer.append(header);
        writer.var32(count);
      } else {
        if (count != 0) writer.unsupported();
        if (protocol <= 686) {
          writer.one();
          writer.append(header.substr(1));
        } else writer.append(header);
      }
    }
    void Container(const P2225FullContainerNameView& container, std::uint32_t slot_count) const {
      // The pinned p712 gophertunnel uses a bare slot type for responses.
      if (protocol <= 712 && container.dynamic_id) writer.unsupported();
      writer.append(protocol <= 712 ? container.raw_bytes.substr(0, 1) : container.raw_bytes);
      writer.var32(slot_count);
    }
    void Slot(const detail::P2225StackResponseSlotView& slot) const {
      constexpr std::string_view empty_field("\0", 1);
      if (slot.address_and_count_bytes[0] != slot.address_and_count_bytes[1]) writer.unsupported();
      writer.append(slot.address_and_count_bytes);
      writer.append(slot.stack_id_bytes.value_or(empty_field));
      if (protocol < 766) {
        writer.append(slot.filtered_name_bytes.value_or(slot.custom_name_bytes));
      } else {
        if (slot.filtered_name_bytes == empty_field && slot.custom_name_bytes != empty_field)
          writer.unsupported();
        writer.append(slot.custom_name_bytes);
        writer.append(slot.filtered_name_bytes.value_or(empty_field));
      }
      writer.append(slot.durability_bytes);
    }
  };
  const auto read = detail::ReadP2225StackResponse(body, Visitor{writer, protocol});
  if (read == Read::Malformed) return Status::Malformed;
  if (read == Read::Unsupported) return Status::Unsupported;
  return writer.finish(output);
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
