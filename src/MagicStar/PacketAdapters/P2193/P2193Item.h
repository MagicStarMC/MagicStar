#ifndef MAGICSTAR_PACKET_ADAPTERS_P2193_ITEM_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2193_ITEM_H_

#include <cstdint>
#include <optional>
#include <string>

#include "MagicStar/PacketAdapters/Common/ItemIdentity.h"
#include "MagicStar/PacketAdapters/P2193/P2193BlockProjection.h"
#include "MagicStar/PacketAdapters/P2193/P2193ItemRegistry.h"
#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

namespace magicstar::packet_adapters {

using P2193NumericItemResolver = std::optional<ItemIdentity> (*)(
    std::int16_t item_id, std::uint32_t metadata);

namespace detail {

inline std::string WriteItemInstanceNewWithIds(const P2225ItemInstanceNewView& item,
                                               std::int16_t item_id,
                                               std::uint32_t block_id) {
  std::string converted(item.prefix_bytes);
  const auto item_bits = static_cast<std::uint16_t>(item_id);
  converted[0] = static_cast<char>(item_bits & 0xffU);
  converted[1] = static_cast<char>(item_bits >> 8);
  converted.append(item.stack_network_id_bytes);
  wire::appendVarUInt32(converted, block_id);
  converted.append(item.user_data_bytes);
  return converted;
}

[[nodiscard]] inline std::optional<std::string> WriteP2193ItemInstanceNew(
    const P2225ItemInstanceNewView& item, const P2193ItemBinding& binding) {
  const auto item_id = binding.ToTargetItemId(item.item_id);
  if (!item_id || (item.item_id == 0 && item.block_network_id != 0)) return std::nullopt;
  const auto block = item.block_network_id == 0 ? std::optional<std::uint32_t>{0}
                                               : ProjectP2225BlockNetworkIdToP2193(item.block_network_id);
  if (!block) return std::nullopt;
  return WriteItemInstanceNewWithIds(item, *item_id, *block);
}

[[nodiscard]] inline std::optional<std::string> WriteP2225ItemInstanceNewFromP2193(
    const P2225ItemInstanceNewView& item, const P2193ItemBinding& binding,
    P2193NumericItemResolver resolve) {
  if (item.item_id == 0) {
    if (item.block_network_id != 0) return std::nullopt;
    return std::string(item.raw_bytes);
  }
  const auto item_id = binding.ToSourceItemId(item.item_id);
  if (!item_id || !resolve) return std::nullopt;
  const auto identity = resolve(*item_id, item.metadata);
  if (!identity) return std::nullopt;
  const auto expected_block = identity->blockNetworkId == 0 ? std::optional<std::uint32_t>{0}
      : ProjectP2225BlockNetworkIdToP2193(identity->blockNetworkId);
  if (!expected_block || *expected_block != item.block_network_id) return std::nullopt;
  return WriteItemInstanceNewWithIds(item, *item_id, identity->blockNetworkId);
}

}  // namespace detail
}  // namespace magicstar::packet_adapters
#endif  // MAGICSTAR_PACKET_ADAPTERS_P2193_ITEM_H_
