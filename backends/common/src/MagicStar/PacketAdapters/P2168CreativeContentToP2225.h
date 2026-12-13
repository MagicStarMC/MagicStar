#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "MagicStar/PacketAdapters/P2168CatalogItemToP2225.h"
#include "MagicStar/PacketAdapters/P2225CreativeContentReader.h"

namespace magicstar::packet_adapters {

// Creative requests use the backend's assigned entry IDs and group references.
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2168CreativeContentToP2225(
    std::string_view body, std::string& output, const P2168ToP2225ItemBinding& binding) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;

  struct CreativeCatalogWriter {
    const P2168ToP2225ItemBinding& binding;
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
      detail::WriteP2168CatalogItemForClient(writer, group.icon, binding);
    }
    void BeginEntries(std::uint32_t count, std::string_view bytes) {
      creative_ids.reserve(count);
      writer.append(bytes);
    }
    void Entry(const detail::P2225CreativeEntryView& entry) {
      if (entry.group_index >= group_count) invalid_group_index = true;
      creative_ids.push_back(entry.creative_network_id);
      writer.append(entry.creative_network_id_bytes);
      detail::WriteP2168CatalogItemForClient(writer, entry.item, binding);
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
  return visitor.writer.finish(output);
}

}  // namespace magicstar::packet_adapters
