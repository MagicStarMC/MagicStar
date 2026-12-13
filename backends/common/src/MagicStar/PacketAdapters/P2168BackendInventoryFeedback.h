#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P2168InventoryToP2225.h"
#include "MagicStar/PacketAdapters/P2168InventoryTransaction.h"
#include "MagicStar/PacketAdapters/P2225Inventory.h"
#include "MagicStar/PacketAdapters/P2225InventoryTransactionReader.h"
#include "MagicStar/PacketAdapters/P2225StackResponseReader.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline P2225InventoryConversionStatus ValidateP2168RecipeUnlocksForP2225(
    std::string_view body) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;

  detail::P2225InventoryCursor cursor(body);
  const auto operation = cursor.take(sizeof(std::uint32_t));
  const auto count = cursor.var32();
  if (!cursor.countFits(count, 1)) return Status::Malformed;
  for (std::uint32_t index = 0; index < count; ++index) {
    cursor.slice();
    if (!cursor.valid()) return Status::Malformed;
  }
  if (!cursor.finished()) return Status::Malformed;
  return wire::little32(operation) <= 4 ? Status::Converted : Status::Unsupported;
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2168StackResponseToP2225(
    std::string_view body, std::string& output) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;

  detail::P2225InventoryWriter writer;
  struct Visitor : detail::P2225StackResponseValidation {
    detail::P2225InventoryWriter& writer;

    void BeginBatch(std::uint32_t count) const { writer.var32(count); }

    void Response(std::string_view status_and_request_id,
                  std::optional<std::uint32_t> container_count) const {
      writer.append(status_and_request_id);
      if (container_count) {
        writer.one();
        writer.var32(*container_count);
      } else {
        writer.zero();
      }
    }

    void Container(const P2225FullContainerNameView& container,
                   std::uint32_t slot_count) const {
      writer.append(container.raw_bytes);
      writer.var32(slot_count);
    }

    void Slot(const detail::P2225StackResponseSlotView& slot) const {
      writer.append(slot.address_and_count_bytes);
      if (slot.stack_id_bytes) {
        writer.one();
        writer.append(*slot.stack_id_bytes);
      } else {
        writer.zero();
      }
      writer.append(slot.custom_name_bytes);
      if (slot.filtered_name_bytes) {
        writer.one();
        writer.append(*slot.filtered_name_bytes);
      } else {
        writer.zero();
      }
      writer.append(slot.durability_bytes);
    }
  };

  using Read = detail::P2225StackResponseRead;
  const auto read = detail::ReadStackResponse(body, detail::StackResponseLayout::P2168,
                                             Visitor{{}, writer});
  if (read == Read::Malformed) return Status::Malformed;
  if (read == Read::Unsupported) return Status::Unsupported;
  return writer.finish(output);
}

[[nodiscard]] inline P2168TransactionStatus ConvertP2168BackendConsumeReplyToP2225(
    std::string_view body, std::string& output,
    const P2168ToP2225ItemBinding& binding) {
  using Status = P2168TransactionStatus;
  constexpr std::uint32_t kReleaseItemVariant = 4;
  constexpr std::int32_t kConsumeAction = 1;
  if (body.size() > kP2168TransactionBodyBudget) return Status::TooLarge;

  detail::P2225InventoryCursor cursor(body);
  detail::P2168InventoryWriter writer;
  detail::P2168TransactionLegacyFields legacy;
  const auto legacy_status =
      detail::CopyP2168TransactionLegacyFields(cursor, writer, legacy);
  if (legacy_status != Status::Converted) return legacy_status;
  if (!cursor.boolean() || !cursor.valid()) return Status::Malformed;
  const auto variant = cursor.var32();
  if (!cursor.valid() || variant > kReleaseItemVariant) return Status::Malformed;
  if (!cursor.boolean() || !cursor.valid()) return Status::Malformed;
  if (variant != kReleaseItemVariant) return Status::Unsupported;
  writer.Var32(variant);

  const auto count = cursor.var32();
  if (!cursor.valid()) return Status::Malformed;
  if (count > 512) return Status::TooLarge;
  if (!cursor.countFits(count, 20)) return Status::Malformed;
  writer.Var32(count);
  bool supported = legacy.request_id == 0 && !legacy.has_slots && count == 1;
  const auto copy_item = [&](detail::P2225InventoryCursor& input,
                             detail::P2168InventoryWriter& target,
                             bool& item_supported) {
    P2225ItemInstanceNewView item;
    if (!ReadP2225ItemInstanceNew(input, item)) return false;
    detail::AppendP2168InventoryItemForP2225(item, target, binding, item_supported);
    return true;
  };

  detail::P2168TransactionActionAddress consume_address;
  for (std::uint32_t index = 0; index < count; ++index) {
    detail::P2168TransactionActionAddress address;
    if (!detail::CopyP2168TransactionAction(cursor, writer, copy_item, supported, address))
      return Status::Malformed;
    consume_address = address;
  }

  detail::P2225TransactionUseView use;
  if (!detail::ReadTransactionUsePrefix(cursor, variant, use) ||
      !detail::ReadTransactionItemAndVectors(cursor, variant, use) ||
      !cursor.finished())
    return Status::Malformed;
  // The main-hand reply is tied to one player-inventory hotbar change.
  if (!supported || use.action != kConsumeAction || use.slot < 0 || use.slot > 8 ||
      consume_address.source != 0 || consume_address.window != 0 ||
      consume_address.slot != static_cast<std::uint32_t>(use.slot) || use.item.item_id == 0)
    return Status::Unsupported;
  writer.Append(use.prefix_bytes);
  detail::AppendP2168InventoryItemForP2225(use.item, writer, binding, supported);
  if (!supported) return Status::Unsupported;
  writer.Append(use.vector_bytes);
  writer.Byte(0);
  auto converted = writer.Release();
  if (converted.size() > kP2168TransactionBodyBudget) return Status::TooLarge;
  output = std::move(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
