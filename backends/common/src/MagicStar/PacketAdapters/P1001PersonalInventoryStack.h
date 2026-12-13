#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P2225Inventory.h"

namespace magicstar::packet_adapters {
namespace p1001_backend {
inline constexpr std::uint32_t kItemStackRequest = 147;
inline constexpr std::uint32_t kItemStackResponse = 148;
}  // namespace p1001_backend

enum class P1001StackSlotScope { PlayerInventory, OpenPersonalInventory, OpenWorldChest, OpenWorkbench };

inline constexpr std::size_t kP1001PersonalStackRequestBodyBudget = 64U * 1024U - 3U;

namespace detail {
enum class P1001StackTransferAction : std::uint8_t { Take, Place, Swap };

inline constexpr std::uint32_t kP1001StackTransferBatchLimit = 64;
inline constexpr std::uint32_t kP1001StackTransferActionLimit = 64;
inline constexpr std::uint8_t kP1001WorkbenchGridContainer = 13;
inline constexpr std::uint8_t kP1001WorkbenchInputSlot = 32;

struct P1001StackTransferSlot {
  P2225FullContainerNameView container;
  std::uint8_t slot;
  std::int32_t handle;
};

[[nodiscard]] inline std::optional<P1001StackTransferSlot> ReadP2225StackTransferSlot(
    P2225InventoryCursor& cursor) {
  const auto container = ReadP2225FullContainerName(cursor);
  const auto slot = cursor.byte();
  const auto handle_bytes = cursor.take(4);
  if (!container || !cursor.valid()) return std::nullopt;
  return P1001StackTransferSlot{*container, slot, std::bit_cast<std::int32_t>(wire::little32(handle_bytes))};
}

inline void AppendP1001StackSigned32(std::string& converted, std::int32_t value) {
  const auto bits = std::bit_cast<std::uint32_t>(value);
  wire::appendVarUInt32(converted, (bits << 1) ^ (0U - (bits >> 31)));
}

inline void AppendP1001StackTransferSlot(std::string& converted, const P1001StackTransferSlot& slot) {
  converted.append(slot.container.raw_bytes);
  converted.push_back(static_cast<char>(slot.slot));
  // BDS interprets zero and previous-request handles in its live inventory.
  AppendP1001StackSigned32(converted, slot.handle);
}

[[nodiscard]] constexpr std::uint8_t P1001PersonalStackSlotCount(
    std::uint8_t name, P1001StackSlotScope scope) {
  switch (name) {
    case 7:   // LevelEntity. Inventory update packets use a separate selector.
      return scope == P1001StackSlotScope::OpenWorldChest ? 27 : 0;
    case 12:  // CombinedHotbarAndInventory
    case 29:  // Inventory
      return 36;
    case kP1001WorkbenchGridContainer:
      return scope == P1001StackSlotScope::OpenWorkbench ? 1 : 0;
    case 28:  // Hotbar
      return 9;
    case 59:  // Cursor
      return scope == P1001StackSlotScope::PlayerInventory ? 0 : 1;
    default:
      return 0;
  }
}

[[nodiscard]] constexpr bool IsP1001StackSlotAllowed(
    std::uint8_t name, std::uint8_t slot, P1001StackSlotScope scope) {
  if (name == kP1001WorkbenchGridContainer) {
    return scope == P1001StackSlotScope::OpenWorkbench && slot == kP1001WorkbenchInputSlot;
  }
  return slot < P1001PersonalStackSlotCount(name, scope);
}

[[nodiscard]] inline P2225InventoryConversionStatus AppendP1001StackTransferSlot(
    P2225InventoryCursor& cursor, std::string& converted, P1001StackSlotScope scope) {
  using Status = P2225InventoryConversionStatus;
  const auto slot = ReadP2225StackTransferSlot(cursor);
  if (!slot) return Status::Malformed;
  if (slot->container.dynamic_id || !IsP1001StackSlotAllowed(slot->container.name, slot->slot, scope)) {
    return Status::Unsupported;
  }
  AppendP1001StackTransferSlot(converted, *slot);
  return Status::Converted;
}

[[nodiscard]] inline P2225InventoryConversionStatus AppendP1001StackTransferRequest(
    P2225InventoryCursor& cursor, std::string& converted, P1001StackSlotScope scope) {
  using Status = P2225InventoryConversionStatus;
  const auto request_start = cursor.offset();
  const auto request_id = cursor.signed32();
  const auto action_count = cursor.var32();
  if (request_id >= 0 || request_id % 2 == 0 || action_count == 0 ||
      action_count > kP1001StackTransferActionLimit || !cursor.countFits(action_count, 2)) {
    return Status::Malformed;
  }
  converted.append(cursor.since(request_start));

  constexpr auto swap_action = static_cast<std::uint8_t>(P1001StackTransferAction::Swap);
  for (std::uint32_t index = 0; index < action_count; ++index) {
    const auto variant = cursor.var32();
    const auto selector = cursor.byte();
    if (!cursor.valid()) return Status::Malformed;
    if (variant > swap_action) return Status::Unsupported;
    if (variant != selector) return Status::Malformed;
    converted.push_back(static_cast<char>(selector));
    if (selector != swap_action) {
      const auto count = cursor.byte();
      if (count == 0 || count > 64) return Status::Malformed;
      converted.push_back(static_cast<char>(count));
    }

    const auto source = AppendP1001StackTransferSlot(cursor, converted, scope);
    if (source != Status::Converted) return source;
    const auto destination = AppendP1001StackTransferSlot(cursor, converted, scope);
    if (destination != Status::Converted) return destination;
  }

  const auto filter_start = cursor.offset();
  const auto filter_count = cursor.var32();
  if (!cursor.valid()) return Status::Malformed;
  if (filter_count != 0) return Status::Unsupported;
  const auto origin = cursor.take(4);
  if (!cursor.valid()) return Status::Malformed;
  if (std::bit_cast<std::int32_t>(wire::little32(origin)) != -1) return Status::Unsupported;
  converted.append(cursor.since(filter_start));
  return Status::Converted;
}

[[nodiscard]] inline bool AppendP1001StackResponseSlot(
    P2225InventoryCursor& cursor, P2225InventoryWriter& writer, std::uint8_t container, P1001StackSlotScope scope) {
  const auto slot_start = cursor.offset();
  const auto slot = cursor.byte();
  const auto hotbar_slot = cursor.byte();
  cursor.byte();  // Count.
  const auto address_and_count = cursor.since(slot_start);
  const auto handle_start = cursor.offset();
  const auto handle = cursor.signed32();
  const auto handle_bytes = cursor.since(handle_start);
  const auto custom_start = cursor.offset();
  cursor.slice();
  const auto custom = cursor.since(custom_start);
  const auto filtered_start = cursor.offset();
  const auto filtered = cursor.slice();
  const auto filtered_bytes = cursor.since(filtered_start);
  const auto durability_start = cursor.offset();
  const auto durability = cursor.signed32();
  if (!cursor.valid() || slot != hotbar_slot) return false;
  if (!IsP1001StackSlotAllowed(container, slot, scope) || handle < 0 || !std::in_range<std::int16_t>(durability)) {
    writer.unsupported();
    return true;
  }

  writer.append(address_and_count);
  if (handle == 0) {
    writer.zero();
  } else {
    writer.one();
    writer.append(handle_bytes);
  }
  writer.append(custom);
  // An empty legacy filtered name delegates to the unfiltered name.
  if (filtered.empty()) {
    writer.zero();
  } else {
    writer.one();
    writer.append(filtered_bytes);
  }
  writer.append(cursor.since(durability_start));
  return true;
}
}  // namespace detail

// The backend validates live container membership, counts and issued handles.
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225PersonalStackRequestToP1001(
    std::string_view body, std::string& output, P1001StackSlotScope scope) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP1001PersonalStackRequestBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  const auto request_count = cursor.var32();
  if (request_count == 0 || request_count > detail::kP1001StackTransferBatchLimit ||
      !cursor.countFits(request_count, 7)) {
    return Status::Malformed;
  }
  std::string converted(cursor.since(0));
  converted.reserve(body.size());
  for (std::uint32_t index = 0; index < request_count; ++index) {
    const auto status = detail::AppendP1001StackTransferRequest(cursor, converted, scope);
    if (status != Status::Converted) return status;
  }
  if (!cursor.finished()) return Status::Malformed;
  if (converted.size() > kP1001PersonalStackRequestBodyBudget) return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP1001PersonalStackResponseToP2225(
    std::string_view body, std::string& output, P1001StackSlotScope scope) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2225InventoryWriter writer;
  const auto response_count = cursor.var32();
  if (!cursor.countFits(response_count, 2)) return Status::Malformed;
  writer.var32(response_count);
  for (std::uint32_t index = 0; index < response_count; ++index) {
    const auto response_start = cursor.offset();
    const auto status = cursor.byte();
    const auto request_id = cursor.signed32();
    if (!cursor.valid()) return Status::Malformed;
    // Both pins share status codes through ScreenStackError (67).
    if (status > 67 || request_id >= 0 || request_id % 2 == 0) writer.unsupported();
    writer.append(cursor.since(response_start));

    const auto container_count = status == 0 ? cursor.var32() : 0;
    if (!cursor.countFits(container_count, 3)) return Status::Malformed;
    if (container_count == 0) {
      writer.zero();
      continue;
    }
    writer.one();
    writer.var32(container_count);
    for (std::uint32_t container = 0; container < container_count; ++container) {
      const auto name = detail::ReadP2225FullContainerName(cursor);
      if (!name) return Status::Malformed;
      const auto slot_count_limit = detail::P1001PersonalStackSlotCount(name->name, scope);
      if (name->dynamic_id || slot_count_limit == 0) writer.unsupported();
      const auto slot_count = cursor.var32();
      if (!cursor.countFits(slot_count, 7)) return Status::Malformed;
      writer.append(name->raw_bytes);
      writer.var32(slot_count);
      for (std::uint32_t slot = 0; slot < slot_count; ++slot) {
        if (!detail::AppendP1001StackResponseSlot(cursor, writer, name->name, scope)) return Status::Malformed;
      }
    }
  }
  return writer.finish(cursor, false, output);
}

}  // namespace magicstar::packet_adapters
