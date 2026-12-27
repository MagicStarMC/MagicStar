#ifndef MAGICSTAR_PACKET_ADAPTERS_P944_INVENTORY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P944_INVENTORY_H_

#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"
#include "MagicStar/PacketAdapters/P2225/P2225EquipmentReader.h"
#include "MagicStar/PacketAdapters/P944/P944Item.h"
#include "MagicStar/PacketAdapters/P944/P944InventoryWindow.h"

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

inline bool WriteP944InventoryStorage(const P2225ItemInstanceNewView& item,
                                       P2225InventoryWriter& writer,
                                       const P944ItemBinding* binding, int protocol) {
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
  P944TransactionWriter(const P944ItemBinding* binding, int protocol) : binding_(binding), protocol_(protocol) {}

  void Header(const P2225TransactionHeaderView& header) {
    if (header.has_legacy != (header.request < -1 && header.request % 2 == 0)) writer_.unsupported();
    WriteP944Signed(writer_, header.request);
    if (header.has_legacy) {
      P2225InventoryCursor cursor(header.legacy_slots);
      const auto count = cursor.var32();
      for (std::uint32_t index = 0; index < count && cursor.valid(); ++index) {
        cursor.byte();
        if (cursor.slice().size() > 89) writer_.unsupported();
      }
      writer_.append(header.legacy_slots);
    } else if (header.request != 0) {
      // Standalone legacy transactions carry a slots list for every nonzero request.
      writer_.zero();
    }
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
    if (!use.fitsLegacyMainHand(3)) writer_.unsupported();
    if (use.trigger > 2 || (use.face > 5 && use.face != 255)) writer_.unsupported();
    const bool hasPrediction = protocol_ > 686;
    writer_.var32(static_cast<std::uint32_t>(use.action));
    if (hasPrediction) writer_.var32(use.trigger);
    const auto& [x, y, z] = use.coordinates;
    WriteP944Signed(writer_, x);
    if (protocol_ <= 924) writer_.var32(std::bit_cast<std::uint32_t>(y));
    else WriteP944Signed(writer_, y);
    WriteP944Signed(writer_, z);
    WriteP944Signed(writer_, use.face == 255 ? -1 : use.face);
    WriteP944Signed(writer_, use.slot);
    WriteP944BoundInstance(writer_, use.item, binding_);
    writer_.append(use.vector_bytes);
    const auto project = SelectLegacyBlockProjector(protocol_);
    const auto block = use.block == 0 ? std::optional<std::uint32_t>{0} : project(use.block);
    if (!block) writer_.unsupported();
    writer_.var32(block.value_or(0));
    if (hasPrediction) writer_.append(use.prediction_bytes.substr(0, protocol_ <= 924 ? 1 : 2));
  }

  void UseItemOnActor(const P2225TransactionUseView& use) {
    if (!use.fitsLegacyMainHand(1)) writer_.unsupported();
    if (!use.runtime_nonzero) writer_.unsupported();
    std::size_t offset = 0;
    if (!wire::readVarUInt<std::uint64_t>(use.prefix_bytes, offset)) writer_.unsupported();
    writer_.append(use.prefix_bytes.substr(0, offset));
    WriteUseTail(use);
  }

  void ReleaseItem(const P2225TransactionUseView& use) {
    if (!use.fitsLegacyMainHand(1)) writer_.unsupported();
    WriteUseTail(use);
  }

  P944InventoryStatus Finish(const P2225InventoryCursor& cursor, std::string& output) {
    return writer_.finish(cursor, false, output);
  }

 private:
  void WriteUseTail(const P2225TransactionUseView& use) {
    writer_.var32(static_cast<std::uint32_t>(use.action));
    WriteP944Signed(writer_, use.slot);
    WriteP944BoundInstance(writer_, use.item, binding_);
    writer_.append(use.vector_bytes);
  }
  P2225InventoryWriter writer_;
  const P944ItemBinding* binding_;
  int protocol_;
};

}  // namespace detail

[[nodiscard]] inline P944InventoryStatus ConvertP2225InventoryContentToP944(
    std::string_view body, std::string& output, const P944ItemBinding* binding,
    Legacy924Or944 target = Legacy924Or944::P944, int protocol = 944, P944InventoryWindow* opened = nullptr) {
  using Status = P944InventoryStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2225InventoryWriter writer;
  const auto window = cursor.var32();
  const auto count = cursor.var32();
  if (!cursor.countFits(count, 8)) return Status::Malformed;
  writer.append(cursor.since(0));
  for (std::uint32_t index = 0; index < count; ++index)
    if (!detail::ConvertP944InventoryItem(cursor, writer, binding)) return Status::Malformed;
  const auto container = detail::ReadP2225FullContainerName(cursor);
  if (!container) return Status::Malformed;
  detail::WriteP944InventoryContainer(writer, *container, target, protocol, count);
  P2225ItemInstanceNewView storage;
  if (!ReadP2225ItemInstanceNew(cursor, storage) ||
      !detail::WriteP944InventoryStorage(storage, writer, binding, protocol)) return Status::Malformed;
  const auto status = writer.finish(cursor, false, output);
  if (status == Status::Converted && opened) opened->observeContents(window, count, *container, storage);
  return status;
}

[[nodiscard]] inline P944InventoryStatus ConvertP2225InventorySlotToP944(
    std::string_view body, std::string& output, const P944ItemBinding* binding,
    Legacy924Or944 target = Legacy924Or944::P944, int protocol = 944, P944InventoryWindow opened = {}) {
  using Status = P944InventoryStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2225InventoryWriter writer;
  const auto window = cursor.byte();
  const auto slot = cursor.var32();
  writer.var32(window);
  writer.var32(slot);
  const auto has_container = cursor.boolean();
  const auto container = has_container ? detail::ReadP2225FullContainerName(cursor) : std::nullopt;
  if (has_container && !container) return Status::Malformed;
  const auto has_storage = cursor.boolean();
  P2225ItemInstanceNewView storage;
  if (has_storage && !ReadP2225ItemInstanceNew(cursor, storage)) return Status::Malformed;
  constexpr std::uint8_t offhand_window = 119, armor_window = 120;
  const bool known_layout = protocol == 944 || protocol == 924 || P121ReadinessBit(protocol) != 0;
  // BDS may explicitly encode an empty backing item on a nameless slot.
  const bool empty_storage = !has_storage || (known_layout && detail::IsP944EmptyItem(storage));
  const bool player_slot = (window == 0 || (known_layout && window == offhand_window && slot == 0)) &&
                           empty_storage;
  if (container) {
    detail::WriteP944InventoryContainer(writer, *container, target, protocol, std::nullopt);
  } else if (known_layout && protocol > 712 && opened.hasChest(window)) {
    if (!opened.matchesChest(window, slot) || !empty_storage) writer.unsupported();
    detail::WriteP944InventoryContainer(writer, {7, std::nullopt, {"\7\0", 2}},
                                        target, protocol, std::nullopt);
  } else if (protocol <= 712 || window == armor_window || player_slot ||
             (!has_storage && protocol == 898 && window <= 100) ||
             (empty_storage && known_layout && opened.matchesMount(window, slot))) {
    // A nameless delta needs the snapshot's unqualified name on older clients.
    // Only slot zero belongs to the offhand. Reusable mount windows need a match.
    detail::WriteP944InventoryContainer(writer, {0, std::nullopt, {"\0\0", 2}},
                                        target, protocol, std::nullopt);
  } else if (cursor.valid()) {
    writer.unsupported();
  }
  if (has_storage) {
    if (!detail::WriteP944InventoryStorage(storage, writer, binding, protocol)) return Status::Malformed;
  } else if (protocol >= 748) {
    writer.zero();
  }
  if (!detail::ConvertP944InventoryItem(cursor, writer, binding)) return Status::Malformed;
  return writer.finish(cursor, false, output);
}

[[nodiscard]] inline P944InventoryStatus ConvertP2225EquipmentToP944(
    std::uint32_t packet_id, std::string_view body, std::string& output,
    const P944ItemBinding* binding, int protocol = 944, std::uint64_t recipient = 0) {
  using Status = P944InventoryStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  if (packet_id != 31 && packet_id != 32) return Status::Unsupported;
  const auto remote = binding && detail::IsRemoteEquipment(body, recipient);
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
    const auto encoded = detail::WriteP944ItemInstance(item, binding);
    if (encoded) writer.append(*encoded);
    else if (remote && item.item_id) writer.zero();
    else writer.unsupported();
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
      if (protocol < 712 && container.dynamic_id) writer.unsupported();
      writer.append(protocol <= 712 ? container.raw_bytes.substr(0, 1) : container.raw_bytes);
      // Stock 1.21.20 writes a fixed little-endian ID even for ordinary containers.
      if (protocol == 712)
        writer.append(container.dynamic_id ? container.raw_bytes.substr(2) : std::string_view("\0\0\0\0", 4));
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
    Legacy924Or944 target = Legacy924Or944::P944, int protocol = 0) {
  using Status = P944InventoryStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  if (binding) protocol = binding->protocol();
  else if (protocol == 0) protocol = target == Legacy924Or944::P924 ? 924 : 944;
  detail::P944TransactionWriter writer(binding, protocol);
  const auto status = detail::ReadP2225InventoryTransaction(cursor, writer);
  if (status == detail::P2225TransactionReadStatus::Malformed) return Status::Malformed;
  if (status == detail::P2225TransactionReadStatus::TooLarge) return Status::TooLarge;
  return writer.Finish(cursor, output);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P944_INVENTORY_H_
