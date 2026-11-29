#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_CREATIVE_CONTENT_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_CREATIVE_CONTENT_H_

#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"
#include "MagicStar/PacketAdapters/P2168/P2168CatalogItems.h"
#include "MagicStar/PacketAdapters/P2225/P2225CreativeContentReader.h"

namespace magicstar::packet_adapters {

struct P2168CreativeContentDiagnostics {
  std::uint32_t source_group_count = 0;
  std::uint32_t source_entry_count = 0;
  std::uint32_t retained_entry_count = 0;
  std::uint32_t filtered_entry_count = 0;
  std::uint32_t replaced_group_icon_count = 0;
};

// Output and diagnostics are published together only on Converted. Parsing
// continues after unavailable references so malformed input takes precedence.
[[nodiscard]] inline P2225InventoryConversionStatus
ConvertP2225CreativeContentToP2168(
    std::string_view body, const P2168ItemBinding& binding, std::string& output,
    P2168CreativeContentDiagnostics* diagnostics = nullptr) {
  using Status = P2225InventoryConversionStatus;
  using Reference = P2168CatalogReferenceStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2225InventoryWriter groups;
  detail::P2225InventoryWriter entries;
  P2168CreativeContentDiagnostics parsed;
  struct Visitor {
    const P2168ItemBinding& binding;
    detail::P2225InventoryWriter& groups;
    detail::P2225InventoryWriter& entries;
    P2168CreativeContentDiagnostics& parsed;
    bool unsupported = false;
    bool invalid_group_index = false;

    void BeginGroups(std::uint32_t count, std::string_view bytes) {
      parsed.source_group_count = count;
      groups.append(bytes);
    }
    void BeginEntries(std::uint32_t count, std::string_view) {
      parsed.source_entry_count = count;
    }
    void Group(const detail::P2225CreativeGroupView& group) {
      groups.append(group.category_bytes);
      groups.append(group.name_bytes);
      const auto status = detail::ClassifyP2168CatalogItem(group.icon, binding);
      if (status == Reference::UnknownSource) {
        unsupported = true;
      } else if (status == Reference::KnownUnavailable) {
        // Modern Item always retains count, metadata, block and user-data
        // length even for air. Never reuse unvalidated fields from an
        // unavailable icon.
        groups.append(std::string_view("\0\0\0\0\0\0", 6));
        ++parsed.replaced_group_icon_count;
      } else {
        const auto item = detail::WriteP2168Item(group.icon, binding);
        if (item)
          groups.append(*item);
        else
          unsupported = true;
      }
    }
    void Entry(const detail::P2225CreativeEntryView& entry) {
      if (entry.group_index >= parsed.source_group_count &&
          entry.group_index != std::numeric_limits<std::uint32_t>::max()) {
        invalid_group_index = true;
      }
      const auto status = detail::ClassifyP2168CatalogItem(entry.item, binding);
      if (status == Reference::UnknownSource) {
        unsupported = true;
      } else if (status == Reference::KnownUnavailable) {
        ++parsed.filtered_entry_count;
      } else {
        const auto item = detail::WriteP2168Item(entry.item, binding);
        if (item) {
          entries.append(entry.creative_network_id_bytes);
          entries.append(*item);
          entries.append(entry.group_index_bytes);
          ++parsed.retained_entry_count;
        } else {
          unsupported = true;
        }
      }
    }
  } visitor{binding, groups, entries, parsed};
  if (!detail::ReadP2225CreativeContent(cursor, visitor) ||
      visitor.invalid_group_index) {
    return Status::Malformed;
  }
  std::string entry_bytes;
  auto status = entries.finish(cursor, visitor.unsupported, entry_bytes);
  if (status != Status::Converted) return status;
  groups.var32(parsed.retained_entry_count);
  groups.append(entry_bytes);
  status = groups.finish(cursor, false, output);
  if (status == Status::Converted && diagnostics) *diagnostics = parsed;
  return status;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_CREATIVE_CONTENT_H_
