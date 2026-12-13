#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2193ItemToP2225.h"

namespace magicstar::packet_adapters {

struct P2225ToP2193ItemAccess {
  const P2193ToP2225ItemBinding& binding;
  P2193NumericItemResolver resolve = nullptr;
};

namespace detail {

[[nodiscard]] inline std::optional<std::uint32_t> ResolveP2193ItemBlockForClientClaim(
    std::int16_t backend_id, std::uint32_t aux, std::uint32_t client_block_id,
    const P2225ToP2193ItemAccess& access) {
  const auto client_item_id = access.binding.ToClientItemId(backend_id);
  if (backend_id == 0 || !client_item_id || !access.resolve) return std::nullopt;

  const auto identity = access.resolve(backend_id, aux);
  if (!identity || access.binding.FindBackendItemId(identity->identifier) != backend_id)
    return std::nullopt;

  // Verify the claim against the same item projection used for outbound stacks.
  const auto projected_block =
      ProjectP2193ItemBlockToP2225(backend_id, *client_item_id, aux, identity->blockNetworkId);
  if (projected_block != client_block_id) return std::nullopt;
  return identity->blockNetworkId;
}

[[nodiscard]] inline std::optional<std::string> WriteP2193ItemInstanceNewFromP2225(
    const P2225ItemInstanceNewView& item, const P2225ToP2193ItemAccess& access) {
  if (IsEmptyP2193ItemInstanceNew(item)) return std::string(item.raw_bytes);
  const auto backend_id = access.binding.ToBackendItemId(item.item_id);
  if (!backend_id) return std::nullopt;
  const auto backend_block =
      ResolveP2193ItemBlockForClientClaim(*backend_id, item.metadata, item.block_network_id, access);
  if (!backend_block) return std::nullopt;
  return WriteItemInstanceNewWithIds(item, *backend_id, *backend_block);
}

}  // namespace detail

[[nodiscard]] inline P2193InventoryStatus ConvertP2225ItemInstanceNewToP2193(
    std::string_view body, std::string& output, const P2225ToP2193ItemAccess& access) {
  using Status = P2193InventoryStatus;
  if (body.size() > kP2193InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  P2225ItemInstanceNewView item;
  if (!ReadP2225ItemInstanceNew(cursor, item) || !cursor.finished()) return Status::Malformed;
  auto converted = detail::WriteP2193ItemInstanceNewFromP2225(item, access);
  if (!converted) return Status::Unsupported;
  if (converted->size() > kP2193InventoryBodyBudget) return Status::TooLarge;
  output.swap(*converted);
  return Status::Converted;
}

[[nodiscard]] inline P2193InventoryStatus ConvertP2225MobEquipmentToP2193(
    std::string_view body, std::string& output, std::uint64_t player_runtime_id,
    const P2225ToP2193ItemAccess& access) {
  using Status = P2193InventoryStatus;
  if (body.size() > kP2193EquipmentBodyBudget) return Status::TooLarge;
  std::size_t runtime_end = 0;
  const auto runtime_id = wire::readVarUInt<std::uint64_t>(body, runtime_end);
  if (!runtime_id) return Status::Malformed;
  detail::P2225InventoryCursor cursor(body.substr(runtime_end));
  P2225ItemInstanceNewView item;
  if (!ReadP2225ItemInstanceNew(cursor, item)) return Status::Malformed;
  const auto slots = cursor.take(3);
  if (!cursor.finished()) return Status::Malformed;
  if (player_runtime_id == 0 || *runtime_id != player_runtime_id) return Status::Unsupported;
  const auto encoded = detail::WriteP2193ItemInstanceNewFromP2225(item, access);
  if (!encoded) return Status::Unsupported;
  if (encoded->size() > kP2193EquipmentBodyBudget - runtime_end - slots.size()) return Status::TooLarge;
  std::string converted(body.substr(0, runtime_end));
  converted.append(*encoded);
  converted.append(slots);
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
