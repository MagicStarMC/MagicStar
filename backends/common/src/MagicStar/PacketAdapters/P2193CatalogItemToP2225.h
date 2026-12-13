#pragma once

#include <bit>
#include <cstdint>

#include "MagicStar/PacketAdapters/P2193ItemBlockToP2225.h"
#include "MagicStar/PacketAdapters/P2193ItemRegistryToP2225.h"
#include "MagicStar/PacketAdapters/P2225Inventory.h"

namespace magicstar::packet_adapters::detail {

inline void WriteP2225CatalogItemForClient(P2225InventoryWriter& writer,
                                          const P2225ItemView& item,
                                          const P2193ToP2225ItemBinding& binding) {
  const auto item_id = binding.ToClientItemId(item.item_id);
  const auto block_id = std::bit_cast<std::uint32_t>(item.block_network_id);
  if (!item_id || (item.item_id == 0 && block_id != 0)) {
    writer.unsupported();
    return;
  }
  const auto target_block =
      ProjectP2193ItemBlockToP2225(item.item_id, *item_id, item.metadata, block_id);
  if (!target_block) {
    writer.unsupported();
    return;
  }

  const auto zigzag = [](std::uint32_t bits) { return (bits << 1) ^ (0U - (bits >> 31)); };
  writer.var32(zigzag(static_cast<std::uint32_t>(*item_id)));
  writer.append(item.count_and_metadata_bytes);
  writer.var32(zigzag(*target_block));
  writer.append(item.user_data_bytes);
}

}  // namespace magicstar::packet_adapters::detail
