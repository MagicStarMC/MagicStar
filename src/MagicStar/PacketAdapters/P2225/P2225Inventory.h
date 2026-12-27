#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_INVENTORY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_INVENTORY_H_

#include "MagicStar/PacketAdapters/P2225/P2225BlockProjection.h"
#include "MagicStar/PacketAdapters/P2225/P2225EquipmentReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225InventoryContentReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225InventorySlotReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225InventoryTransactionReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225Item.h"
#include "MagicStar/Translation/StackResponse.h"

namespace magicstar::packet_adapters {

namespace detail {

enum class P1001ItemUse { Authoritative, RemoteEquipment };

inline void WriteP1001InventoryItem(const P2225ItemInstanceNewView& item,
                                    P2225InventoryWriter& writer, P1001ItemUse use = P1001ItemUse::Authoritative) {
  const auto mapped = item.block_network_id == 0
                    ? std::optional<std::uint32_t>{0}
                    : projectP2225BlockNetworkIdToP1001(item.block_network_id);
  if (!mapped) {
    if (use == P1001ItemUse::RemoteEquipment && item.item_id) writer.append(kEmptyNetworkItem);
    else writer.unsupported();
    return;
  }
  writer.append(item.prefix_bytes);
  if (item.has_stack_network_id) {
    // The p1001 New grammar retains a zero tag before the signed network ID.
    writer.zero();
  }
  writer.append(item.stack_network_id_bytes);
  writer.var32(*mapped);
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
    if (!use.fitsLegacyMainHand(maximum)) writer_.unsupported();
    writer_.append(use.prefix_bytes);
    WriteP1001InventoryItem(use.item, writer_);
    writer_.append(use.vector_bytes);
  }
  P2225InventoryWriter writer_;
};
}  // namespace detail

[[nodiscard]] inline P2225InventoryConversionStatus
convertP2225MobEquipmentToP1001(std::string_view body, std::string& output, std::uint64_t recipient = 0) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) {
    return Status::TooLarge;
  }
  detail::P2225InventoryWriter writer;
  const auto use = detail::IsRemoteEquipment(body, recipient) ? detail::P1001ItemUse::RemoteEquipment
                                                             : detail::P1001ItemUse::Authoritative;
  const auto status = detail::VisitP2225Equipment(
      body, detail::P2225EquipmentLayout::HeldItem,
      [&](std::string_view bytes) {
        writer.append(bytes);
        return Status::Converted;
      },
      [&](const P2225ItemInstanceNewView& item) {
        detail::WriteP1001InventoryItem(item, writer, use);
        return Status::Converted;
      });
  if (status != Status::Converted) return status;
  return writer.finish(output);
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
      [&](const P2225FullContainerNameView& container) {
        if (container.name > 70) return Status::Malformed;
        if (container.name > 66) writer.unsupported();
        writer.append(container.raw_bytes);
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
  const auto container = slot.container ? slot.container->name : 0;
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
  for (const auto& item : slot.items()) {
    detail::WriteP1001InventoryItem(item, writer);
  }
  return writer.finish(output);
}

[[nodiscard]] inline P2225InventoryConversionStatus
convertP2225ItemStackResponseToP1001(std::string_view body, std::string& output) {
  return translation::TranslateStackResponse(2225, 1001, body, output);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_INVENTORY_H_
