#pragma once

#include <bit>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P1001ItemRegistryToP2225.h"
#include "MagicStar/PacketAdapters/P2225Inventory.h"

namespace magicstar::packet_adapters {

struct P1001ExactBlockProjection {
  using Lookup = std::function<std::optional<std::uint32_t>(std::uint32_t)>;
  Lookup lookup{};

  [[nodiscard]] std::optional<std::uint32_t> ProjectBlock(std::uint32_t backend_id) const {
    if (backend_id == 0 || !lookup) return std::nullopt;
    const auto client_id = lookup(backend_id);
    if (!client_id || *client_id == 0) return std::nullopt;
    return client_id;
  }
};

struct P1001InventoryUpdateAddress {
  std::uint32_t window;
  std::uint32_t slots_or_index;
  std::optional<std::uint8_t> selector;
  bool dynamic;
};

namespace detail {

inline constexpr std::uint8_t kP1001LastInventoryContainer = 66;
inline constexpr std::string_view kP1001EmptyInventoryItem("\0\0\0\0\0\0\0\0", 8);

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP1001ItemBlockForP2225(
    std::uint32_t backend_id, const P1001ExactBlockProjection* exact_blocks) {
  if (backend_id == 0) return 0;
  return exact_blocks ? exact_blocks->ProjectBlock(backend_id) : std::nullopt;
}

[[nodiscard]] inline P2225InventoryConversionStatus AppendP1001LegacyActorItemForP2225(
    std::int32_t backend_id, P2225InventoryCursor& source, P2225InventoryWriter& target,
    const P1001ToP2225ItemBinding& binding, const P1001ExactBlockProjection* exact_blocks) {
  using Status = P2225InventoryConversionStatus;
  if (!source.valid() || !std::in_range<std::int16_t>(backend_id)) return Status::Malformed;
  if (backend_id == 0) {
    target.append(kP1001EmptyInventoryItem);
    return Status::Converted;
  }
  const auto fields_start = source.offset();
  const auto count = ReadP2225ItemFixed16(source);
  source.var32();  // Aux.
  const auto has_stack_id = source.boolean();
  const auto stack_id = has_stack_id ? source.signed32() : 0;
  const auto fields = source.since(fields_start);
  // The legacy ItemInstance ZigZag-encodes the same unsigned block ID bit pattern.
  const auto block = std::bit_cast<std::uint32_t>(source.signed32());
  const auto user_data_start = source.offset();
  source.slice();
  if (!source.valid()) return Status::Malformed;
  const auto client_id = binding.ToClientItemId(backend_id);
  const auto client_block = ProjectP1001ItemBlockForP2225(block, exact_blocks);
  if (!client_id || !client_block || count == 0 || (has_stack_id && stack_id == 0) ||
      binding.MatchesBackendItemName(static_cast<std::int16_t>(backend_id), "minecraft:air")) {
    return Status::Unsupported;
  }
  const auto bits = static_cast<std::uint16_t>(*client_id);
  const char id[]{static_cast<char>(bits), static_cast<char>(bits >> 8)};
  target.append({id, sizeof(id)});
  target.append(fields);
  target.var32(*client_block);
  target.append(source.since(user_data_start));
  return Status::Converted;
}

[[nodiscard]] inline P2225InventoryConversionStatus AppendP1001InventoryItemForP2225(
    P2225InventoryCursor& cursor, P2225InventoryWriter& writer, const P1001ToP2225ItemBinding& binding,
    const P1001ExactBlockProjection* exact_blocks = nullptr) {
  using Status = P2225InventoryConversionStatus;
  const auto item_start = cursor.offset();
  const auto source_id = std::bit_cast<std::int16_t>(ReadP2225ItemFixed16(cursor));
  const auto fields_start = cursor.offset();
  cursor.take(2);
  cursor.var32();
  const auto has_stack_id = cursor.boolean();
  const auto fields = cursor.since(fields_start);
  const auto selector = has_stack_id ? cursor.var32() : 0;
  if (!cursor.valid()) return Status::Malformed;
  if (selector != 0) return Status::Unsupported;
  const auto handle_start = cursor.offset();
  if (has_stack_id) cursor.signed32();
  const auto handle = cursor.since(handle_start);
  const auto block_id = cursor.var32();
  const auto user_data_start = cursor.offset();
  cursor.slice();
  if (!cursor.valid()) return Status::Malformed;

  if (source_id == 0) {
    if (cursor.since(item_start) != kP1001EmptyInventoryItem) writer.unsupported();
    writer.append(kP1001EmptyInventoryItem);
    return Status::Converted;
  }

  const auto client_id = binding.ToClientItemId(source_id);
  const auto client_block = ProjectP1001ItemBlockForP2225(block_id, exact_blocks);
  if (!client_id || !client_block) {
    writer.unsupported();
    return Status::Converted;
  }
  const auto id_bits = std::bit_cast<std::uint16_t>(*client_id);
  const char id_bytes[]{static_cast<char>(id_bits & 0xffU), static_cast<char>(id_bits >> 8)};
  writer.append({id_bytes, sizeof(id_bytes)});
  writer.append(fields);
  writer.append(handle);
  writer.var32(*client_block);
  writer.append(cursor.since(user_data_start));
  return Status::Converted;
}

}  // namespace detail

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP1001InventoryContentToP2225(
    std::string_view body, std::string& output, const P1001ToP2225ItemBinding& binding,
    P1001InventoryUpdateAddress* address = nullptr, const P1001ExactBlockProjection* exact_blocks = nullptr) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2225InventoryWriter writer;
  const auto window = cursor.var32();
  const auto count_start = cursor.offset();
  const auto count = cursor.var32();
  if (!cursor.countFits(count, detail::kP1001EmptyInventoryItem.size())) return Status::Malformed;

  // Native 2225 writes InventoryContent's signed ContainerID widened to uint32.
  const auto client_window = detail::WidenP2225InventoryWindow(window);
  if (window != client_window && !std::in_range<std::uint8_t>(window)) writer.unsupported();
  writer.var32(client_window);
  writer.append(cursor.since(count_start));
  for (std::uint32_t index = 0; index < count; ++index) {
    const auto status = detail::AppendP1001InventoryItemForP2225(cursor, writer, binding, exact_blocks);
    if (status != Status::Converted) return status;
  }
  const auto container = detail::ReadP2225FullContainerName(cursor);
  if (!container) return Status::Malformed;
  if (container->name > detail::kP1001LastInventoryContainer) writer.unsupported();
  writer.append(container->raw_bytes);
  const auto status = detail::AppendP1001InventoryItemForP2225(cursor, writer, binding, exact_blocks);
  if (status != Status::Converted) return status;
  const auto result = writer.finish(cursor, false, output);
  if (result == Status::Converted && address) {
    *address = {client_window, count, container->name, container->dynamic_id.has_value()};
  }
  return result;
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP1001InventorySlotToP2225(
    std::string_view body, std::string& output, const P1001ToP2225ItemBinding& binding,
    P1001InventoryUpdateAddress* address = nullptr, const P1001ExactBlockProjection* exact_blocks = nullptr) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2225InventoryWriter writer;
  const auto window = cursor.var32();
  const auto header_start = cursor.offset();
  const auto index = cursor.var32();
  std::optional<P2225FullContainerNameView> container;
  if (cursor.boolean()) {
    container = detail::ReadP2225FullContainerName(cursor);
    if (!container) return Status::Malformed;
    if (container->name > detail::kP1001LastInventoryContainer) writer.unsupported();
  }
  const auto has_storage = cursor.boolean();
  if (!cursor.valid()) return Status::Malformed;
  // Packet 50 carries the same unsigned-byte window in a legacy VarUInt.
  if (!std::in_range<std::uint8_t>(window)) writer.unsupported();
  const auto client_window = static_cast<char>(static_cast<std::uint8_t>(window));
  writer.append({&client_window, 1});
  writer.append(cursor.since(header_start));
  if (has_storage) {
    const auto status = detail::AppendP1001InventoryItemForP2225(cursor, writer, binding, exact_blocks);
    if (status != Status::Converted) return status;
  }
  const auto status = detail::AppendP1001InventoryItemForP2225(cursor, writer, binding, exact_blocks);
  if (status != Status::Converted) return status;
  const auto result = writer.finish(cursor, false, output);
  if (result == Status::Converted && address) {
    *address = {window, index, container ? std::optional{container->name} : std::nullopt,
                container && container->dynamic_id.has_value()};
  }
  return result;
}

}  // namespace magicstar::packet_adapters
