#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/ItemIdentity.h"
#include "MagicStar/PacketAdapters/P2168InventoryToP2225.h"

namespace magicstar::packet_adapters {

struct P2225ToP2168ItemAccess {
  const P2168ToP2225ItemBinding& binding;
  std::optional<ItemIdentity> (*resolve)(std::int16_t, std::uint32_t) = nullptr;
};

namespace detail {

[[nodiscard]] inline std::optional<std::string> WriteP2168ItemInstanceNewFromP2225(
    const P2225ItemInstanceNewView& item, const P2225ToP2168ItemAccess& access) {
  if (item.item_id == 0) {
    if (!IsCanonicalP2168EmptyInventoryItem(item)) return std::nullopt;
    return std::string(item.raw_bytes);
  }

  const auto backend_id = access.binding.ToBackendItemId(item.item_id);
  if (!backend_id || !access.resolve) return std::nullopt;
  const auto identity = access.resolve(*backend_id, item.metadata);
  if (!identity || access.binding.FindBackendItemId(identity->identifier) != backend_id)
    return std::nullopt;

  // Check the client claim against the backend identity's exact outbound
  // block projection. Terrain display substitutions cannot prove item identity.
  const auto client_block = identity->blockNetworkId == 0
                                ? std::optional<std::uint32_t>{0}
                                : ProjectP2168ExactBlockNetworkIdToP2225(identity->blockNetworkId);
  if (!client_block || *client_block != item.block_network_id) return std::nullopt;
  return WriteItemInstanceNewWithIds(item, *backend_id, identity->blockNetworkId);
}

}  // namespace detail

[[nodiscard]] inline P2168InventoryStatus ConvertP2225ItemInstanceNewToP2168(
    std::string_view body, std::string& output, const P2225ToP2168ItemAccess& access) {
  using Status = P2168InventoryStatus;
  if (body.size() > kP2168InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  P2225ItemInstanceNewView item;
  if (!ReadP2225ItemInstanceNew(cursor, item) || !cursor.finished()) return Status::Malformed;

  auto converted = detail::WriteP2168ItemInstanceNewFromP2225(item, access);
  if (!converted) return Status::Unsupported;
  if (converted->size() > kP2168InventoryBodyBudget) return Status::TooLarge;
  output.swap(*converted);
  return Status::Converted;
}

[[nodiscard]] inline P2168InventoryStatus ConvertP2225HotbarEquipmentToP2168(
    std::string_view body, std::string& output, std::uint64_t player_runtime_id,
    const P2225ToP2168ItemAccess& access) {
  using Status = P2168InventoryStatus;
  constexpr auto kBodyBudget = kP2168EquipmentFrameBudget - 3;
  if (body.size() > kBodyBudget) return Status::TooLarge;
  std::size_t runtime_end = 0;
  const auto runtime_id = wire::readVarUInt<std::uint64_t>(body, runtime_end);
  if (!runtime_id) return Status::Malformed;

  detail::P2225InventoryCursor cursor(body.substr(runtime_end));
  P2225ItemInstanceNewView item;
  if (!ReadP2225ItemInstanceNew(cursor, item)) return Status::Malformed;
  const auto slots = cursor.take(3);
  if (!cursor.finished()) return Status::Malformed;
  if (player_runtime_id == 0 || *runtime_id != player_runtime_id ||
      static_cast<std::uint8_t>(slots[0]) > 8 || static_cast<std::uint8_t>(slots[1]) > 8 || slots[2] != '\0')
    return Status::Unsupported;

  const auto encoded = detail::WriteP2168ItemInstanceNewFromP2225(item, access);
  if (!encoded) return Status::Unsupported;
  if (encoded->size() > kBodyBudget - runtime_end - slots.size()) return Status::TooLarge;
  std::string rewritten(body.substr(0, runtime_end));
  rewritten.append(*encoded);
  rewritten.append(slots);
  output.swap(rewritten);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
