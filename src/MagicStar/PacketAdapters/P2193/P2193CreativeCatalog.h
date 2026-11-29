#ifndef MAGICSTAR_PACKET_ADAPTERS_P2193_CREATIVE_CATALOG_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2193_CREATIVE_CATALOG_H_

#include <algorithm>
#include <bit>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"
#include "MagicStar/PacketAdapters/P2193/P2193BlockProjection.h"
#include "MagicStar/PacketAdapters/P2193/P2193ItemRegistry.h"
#include "MagicStar/PacketAdapters/P2225/P2225CreativeContentReader.h"

namespace magicstar::packet_adapters {

namespace detail {

inline void AppendP2193CatalogSigned32(P2225InventoryWriter& writer,
                                      std::uint32_t bits) {
  writer.var32((bits << 1) ^ (0U - (bits >> 31)));
}

inline void AppendP2193CatalogItem(P2225InventoryWriter& writer,
                                  const P2225ItemView& item,
                                  const P2193ItemBinding& binding) {
  const auto item_id = binding.ToTargetItemId(item.item_id);
  const auto block_id = std::bit_cast<std::uint32_t>(item.block_network_id);
  if (!item_id || (item.item_id == 0 && block_id != 0)) {
    writer.unsupported();
    return;
  }
  const auto target_block = block_id == 0 ? std::optional<std::uint32_t>{0}
                                         : ProjectP2225BlockNetworkIdToP2193(block_id);
  if (!target_block) {
    writer.unsupported();
    return;
  }

  AppendP2193CatalogSigned32(writer, static_cast<std::uint32_t>(*item_id));
  writer.append(item.count_and_metadata_bytes);
  AppendP2193CatalogSigned32(writer, *target_block);
  writer.append(item.user_data_bytes);
}

}  // namespace detail

// Packet 147 refers back to the server's creative IDs. Preserve the complete
// ordering, group indices and creative IDs so BDS retains that lookup.
[[nodiscard]] inline P2225InventoryConversionStatus
ConvertP2225CreativeContentToP2193(std::string_view body, std::string& output,
                                   const P2193ItemBinding& binding) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;

  struct CreativeCatalogWriter {
    const P2193ItemBinding& binding;
    detail::P2225InventoryWriter writer;
    std::vector<std::uint32_t> creative_ids;
    std::uint32_t group_count = 0;
    bool invalid_group_index = false;

    void BeginGroups(std::uint32_t count, std::string_view bytes) {
      group_count = count;
      writer.append(bytes);
    }
    void Group(const detail::P2225CreativeGroupView& group) {
      if (group.category > 6) writer.unsupported();
      writer.append(group.category_bytes);
      writer.append(group.name_bytes);
      detail::AppendP2193CatalogItem(writer, group.icon, binding);
    }
    void BeginEntries(std::uint32_t count, std::string_view bytes) {
      creative_ids.reserve(count);
      writer.append(bytes);
    }
    void Entry(const detail::P2225CreativeEntryView& entry) {
      if (entry.group_index >= group_count) invalid_group_index = true;
      creative_ids.push_back(entry.creative_network_id);
      writer.append(entry.creative_network_id_bytes);
      detail::AppendP2193CatalogItem(writer, entry.item, binding);
      writer.append(entry.group_index_bytes);
    }
  } visitor{binding, {}, {}};

  detail::P2225InventoryCursor cursor(body);
  if (!detail::ReadP2225CreativeContent(cursor, visitor) || visitor.invalid_group_index) {
    return Status::Malformed;
  }
  std::ranges::sort(visitor.creative_ids);
  if (std::ranges::adjacent_find(visitor.creative_ids) != visitor.creative_ids.end()) {
    return Status::Malformed;
  }
  return visitor.writer.finish(cursor, false, output);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2193_CREATIVE_CATALOG_H_
