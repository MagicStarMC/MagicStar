#pragma once

#include <algorithm>
#include <bit>
#include <cstdint>
#include <optional>
#include <tuple>

#include "MagicStar/PacketAdapters/P2168BlockProjectionToP2225.h"
#include "MagicStar/PacketAdapters/P2168CatalogItemToP2225Data.h"
#include "MagicStar/PacketAdapters/P2168ItemRegistryToP2225.h"
#include "MagicStar/PacketAdapters/P2225Inventory.h"

namespace magicstar::packet_adapters::detail {

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2168CatalogItemBlockForClient(
    std::int16_t source_item_id, std::uint32_t metadata, std::uint32_t source_block_id) {
  if (source_block_id == 0) return 0;
  if (source_item_id == 0) return std::nullopt;
  if (const auto exact = ProjectP2168ExactBlockNetworkIdToP2225(source_block_id)) return exact;

  // Changes of block identity require evidence for this item and aux as well.
  const auto key = std::tuple{source_item_id, metadata, source_block_id};
  const auto row_key = [](const P2168CatalogItemBlockRow& row) {
    return std::tuple{row.source_item_id, row.metadata, row.source_block_id};
  };
  const auto& rows = kP2168CatalogItemBlockRows;
  const auto row = std::ranges::lower_bound(rows, key, {}, row_key);
  if (row == rows.end() || row_key(*row) != key) return std::nullopt;
  return row->target_block_id;
}

inline void WriteP2168CatalogVarInt(P2225InventoryWriter& writer, std::int32_t value) {
  const auto bits = std::bit_cast<std::uint32_t>(value);
  writer.var32((bits << 1) ^ (0U - (bits >> 31)));
}

inline void WriteP2168CatalogItemForClient(P2225InventoryWriter& writer,
                                          const P2225ItemView& item,
                                          const P2168ToP2225ItemBinding& binding) {
  const auto item_id = binding.ToClientItemId(item.item_id);
  if (!item_id) {
    writer.unsupported();
    return;
  }
  const auto target_block_id = ProjectP2168CatalogItemBlockForClient(
      static_cast<std::int16_t>(item.item_id), item.metadata,
      std::bit_cast<std::uint32_t>(item.block_network_id));
  if (!target_block_id) {
    writer.unsupported();
    return;
  }

  WriteP2168CatalogVarInt(writer, *item_id);
  writer.append(item.count_and_metadata_bytes);
  WriteP2168CatalogVarInt(writer, std::bit_cast<std::int32_t>(*target_block_id));
  writer.append(item.user_data_bytes);
}

}  // namespace magicstar::packet_adapters::detail
