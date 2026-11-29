#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_ITEM_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_ITEM_H_

#include <bit>
#include <cstdint>
#include <optional>
#include <string>

#include "MagicStar/PacketAdapters/Common/ItemIdentity.h"
#include "MagicStar/PacketAdapters/P2168/P2168BlockProjection.h"
#include "MagicStar/PacketAdapters/P2168/P2168ItemBinding.h"
#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

namespace magicstar::packet_adapters {

using P2168NumericItemResolver = std::optional<ItemIdentity> (*)(
    std::int16_t item_id, std::uint32_t metadata);
using P2168NamedItemResolver = std::optional<ItemIdentity> (*)(
    std::string_view name, std::uint32_t metadata);

struct P2168ItemAccess {
  const P2168ItemBinding* binding = nullptr;
  P2168NumericItemResolver numeric = nullptr;
  P2168NamedItemResolver named = nullptr;
};

namespace detail {

[[nodiscard]] inline std::optional<std::string>
WriteP2225ItemInstanceNewFromP2168(const P2225ItemInstanceNewView& item,
                                   const P2168ItemAccess& access) {
  std::optional<ItemIdentity> identity;
  if (item.item_id == 0) {
    // An empty item is a wire sentinel, not a registered non-air item.
    if (item.block_network_id != 0) return std::nullopt;
    identity = ItemIdentity{"minecraft:air", 0};
  } else {
    if (!access.binding || !access.numeric) return std::nullopt;
    auto advertised_name = access.binding->FindName(item.item_id);
    if (!advertised_name) return std::nullopt;
    identity = access.numeric(item.item_id, item.metadata);
    if (!identity || identity->identifier != *advertised_name)
      return std::nullopt;
  }
  auto claimed_block =
      identity->blockNetworkId == 0
          ? std::optional<std::uint32_t>{0}
          : ProjectP2225BlockNetworkIdToP2168(identity->blockNetworkId);
  if (!claimed_block || *claimed_block != item.block_network_id)
    return std::nullopt;
  std::string bytes(item.prefix_bytes);
  bytes.append(item.stack_network_id_bytes);
  wire::appendVarUInt32(bytes, identity->blockNetworkId);
  bytes.append(item.user_data_bytes);
  return bytes;
}

// These writers consume validated borrowed views. The enclosing packet writer
// enforces its total output budget before publishing any composed body.
[[nodiscard]] inline bool IsP2168EmptyItemInstance(const P2225ItemInstanceNewView& item) {
  return item.item_id == 0 && item.count == 0 && item.metadata == 0 &&
         !item.has_stack_network_id && item.block_network_id == 0 && item.user_data.empty();
}

[[nodiscard]] inline std::optional<std::string> WriteP2168ItemInstanceNew(
    const P2225ItemInstanceNewView& item, const P2168ItemBinding& binding) {
  if (item.item_id != 0 && !binding.FindName(item.item_id)) return std::nullopt;
  auto block = item.block_network_id == 0
                   ? std::optional<std::uint32_t>{0}
                   : ProjectP2225BlockNetworkIdToP2168(item.block_network_id);
  if (!block) return std::nullopt;
  std::string bytes(item.prefix_bytes);
  bytes.append(item.stack_network_id_bytes);
  wire::appendVarUInt32(bytes, *block);
  bytes.append(item.user_data_bytes);
  return bytes;
}

[[nodiscard]] inline std::optional<std::string> WriteP2168Item(
    const P2225ItemView& item, const P2168ItemBinding& binding) {
  if (item.item_id != 0 && !binding.FindName(item.item_id)) return std::nullopt;
  auto source = std::bit_cast<std::uint32_t>(item.block_network_id);
  auto block = source == 0 ? std::optional<std::uint32_t>{0}
                           : ProjectP2225BlockNetworkIdToP2168(source);
  if (!block) return std::nullopt;
  std::string bytes(item.item_id_bytes);
  bytes.append(item.count_and_metadata_bytes);
  auto bits = *block;
  wire::appendVarUInt32(bytes, (bits << 1) ^ (0U - (bits >> 31)));
  bytes.append(item.user_data_bytes);
  return bytes;
}

}  // namespace detail
}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_ITEM_H_
