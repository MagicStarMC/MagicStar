#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/ItemIdentity.h"
#include "MagicStar/PacketAdapters/P1001InventoryToP2225.h"

namespace magicstar::packet_adapters {

namespace p1001_backend {
inline constexpr std::uint32_t kMobEquipment = 31;
}  // namespace p1001_backend

using P1001BackendItemResolver = std::optional<ItemIdentity> (*)(std::int16_t, std::uint32_t);

struct P1001MainHandItemAccess {
  const P1001ToP2225ItemBinding* binding = nullptr;
  P1001BackendItemResolver resolve = nullptr;
  const P1001ExactBlockProjection* exact_blocks = nullptr;
};

inline constexpr std::size_t kP1001MainHandItemBodyBudget = 64U * 1024U - 3U;

namespace detail {

[[nodiscard]] inline bool IsP1001MainHandEquipment(std::string_view slots) {
  return static_cast<std::uint8_t>(slots[0]) <= 8 &&
         static_cast<std::uint8_t>(slots[1]) <= 8 && slots[2] == '\0';
}

[[nodiscard]] inline P2225InventoryConversionStatus FinishP1001MainHandItemForP2225(
    const P2225InventoryCursor& cursor, P2225InventoryWriter& writer, std::string& output) {
  using Status = P2225InventoryConversionStatus;
  std::string converted;
  const auto status = writer.finish(cursor, false, converted);
  if (status != Status::Converted) return status;
  if (converted.size() > kP1001MainHandItemBodyBudget) return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline P2225InventoryConversionStatus AppendP2225MainHandItemForP1001(
    std::string& converted, const P2225ItemInstanceNewView& item, const P1001MainHandItemAccess& access) {
  using Status = P2225InventoryConversionStatus;
  if (!access.binding) return Status::Unsupported;
  if (item.item_id == 0) {
    if (item.raw_bytes != kP1001EmptyInventoryItem) return Status::Unsupported;
    converted.append(item.raw_bytes);
    return Status::Converted;
  }
  if (item.count == 0 || (item.has_stack_network_id && item.stack_network_id == 0) || !access.resolve) {
    return Status::Unsupported;
  }
  const auto backend_id = access.binding->ToBackendItemId(item.item_id);
  if (!backend_id) return Status::Unsupported;
  const auto identity = access.resolve(*backend_id, item.metadata);
  if (!identity || !access.binding->MatchesBackendItemName(*backend_id, identity->identifier)) {
    return Status::Unsupported;
  }
  const auto client_block = ProjectP1001ItemBlockForP2225(identity->blockNetworkId, access.exact_blocks);
  if (!client_block || *client_block != item.block_network_id) return Status::Unsupported;

  const auto id_bits = static_cast<std::uint16_t>(*backend_id);
  converted.push_back(static_cast<char>(id_bits & 0xffU));
  converted.push_back(static_cast<char>(id_bits >> 8));
  converted.append(item.prefix_bytes.substr(2));
  if (item.has_stack_network_id) converted.push_back('\0');
  converted.append(item.stack_network_id_bytes);
  wire::appendVarUInt32(converted, identity->blockNetworkId);
  converted.append(item.user_data_bytes);
  return Status::Converted;
}

}  // namespace detail

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225MainHandEquipmentToP1001(
    std::string_view body, std::string& output, std::uint64_t player_runtime_id,
    const P1001MainHandItemAccess& access) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP1001MainHandItemBodyBudget) return Status::TooLarge;
  std::size_t runtime_end = 0;
  const auto runtime = wire::readVarUInt<std::uint64_t>(body, runtime_end);
  if (!runtime) return Status::Malformed;
  detail::P2225InventoryCursor cursor(body.substr(runtime_end));
  P2225ItemInstanceNewView item;
  if (!ReadP2225ItemInstanceNew(cursor, item)) return Status::Malformed;
  const auto slots = cursor.take(3);
  if (!cursor.finished()) return Status::Malformed;
  if (player_runtime_id == 0 || *runtime != player_runtime_id || !detail::IsP1001MainHandEquipment(slots)) {
    return Status::Unsupported;
  }

  std::string converted(body.substr(0, runtime_end));
  converted.reserve(body.size());
  const auto status = detail::AppendP2225MainHandItemForP1001(converted, item, access);
  if (status != Status::Converted) return status;
  converted.append(slots);
  if (converted.size() > kP1001MainHandItemBodyBudget) return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP1001MainHandEquipmentToP2225(
    std::string_view body, std::string& output, const P1001ToP2225ItemBinding& binding,
    const P1001ExactBlockProjection* exact_blocks = nullptr) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP1001MainHandItemBodyBudget) return Status::TooLarge;
  std::size_t runtime_end = 0;
  const auto runtime = wire::readVarUInt<std::uint64_t>(body, runtime_end);
  if (!runtime) return Status::Malformed;
  detail::P2225InventoryCursor cursor(body.substr(runtime_end));
  detail::P2225InventoryWriter writer;
  writer.append(body.substr(0, runtime_end));
  const auto status = detail::AppendP1001InventoryItemForP2225(cursor, writer, binding, exact_blocks);
  if (status != Status::Converted) return status;
  const auto slots = cursor.take(3);
  if (!cursor.finished()) return Status::Malformed;
  if (*runtime == 0 || !detail::IsP1001MainHandEquipment(slots)) writer.unsupported();
  writer.append(slots);
  return detail::FinishP1001MainHandItemForP2225(cursor, writer, output);
}

}  // namespace magicstar::packet_adapters
