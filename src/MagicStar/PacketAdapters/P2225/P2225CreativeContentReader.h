#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_CREATIVE_CONTENT_READER_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_CREATIVE_CONTENT_READER_H_

#include <cstdint>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

namespace magicstar::packet_adapters::detail {

struct P2225CreativeGroupView {
  std::uint8_t category = 0;
  std::string_view category_bytes;
  std::string_view name;
  std::string_view name_bytes;
  P2225ItemView icon;
};

struct P2225CreativeEntryView {
  std::uint32_t creative_network_id = 0;
  std::string_view creative_network_id_bytes;
  P2225ItemView item;
  std::uint32_t group_index = 0;
  std::string_view group_index_bytes;
};

// Visitors borrow each record only for the callback. Count bounds belong to the
// source grammar; target-specific reference validation belongs to the visitor.
template <class Visitor>
[[nodiscard]] bool ReadP2225CreativeContent(P2225InventoryCursor& cursor,
                                            Visitor& visitor, CatalogWire format = CatalogWire::Grouped) {
  auto start = cursor.offset();
  const auto groups = cursor.var32();
  if (!cursor.countFits(groups, format == CatalogWire::Classic ? 6 : 8)) return false;
  visitor.BeginGroups(groups, cursor.since(start));
  for (std::uint32_t index = 0; index < groups; ++index) {
    P2225CreativeGroupView group;
    start = cursor.offset();
    group.category = cursor.byte();
    if (format == CatalogWire::Classic && cursor.take(3) != std::string_view("\0\0\0", 3)) return false;
    group.category_bytes = cursor.since(start);
    start = cursor.offset();
    group.name = cursor.slice();
    group.name_bytes = cursor.since(start);
    if (!ReadP2225Item(cursor, group.icon, format)) return false;
    visitor.Group(group);
  }
  start = cursor.offset();
  const auto entries = cursor.var32();
  if (!cursor.countFits(entries, format == CatalogWire::Classic ? 3 : 8)) return false;
  visitor.BeginEntries(entries, cursor.since(start));
  for (std::uint32_t index = 0; index < entries; ++index) {
    P2225CreativeEntryView entry;
    start = cursor.offset();
    entry.creative_network_id = cursor.var32();
    entry.creative_network_id_bytes = cursor.since(start);
    if (!ReadP2225Item(cursor, entry.item, format)) return false;
    start = cursor.offset();
    entry.group_index = cursor.var32();
    entry.group_index_bytes = cursor.since(start);
    if (!cursor.valid()) return false;
    visitor.Entry(entry);
  }
  return cursor.finished();
}

}  // namespace magicstar::packet_adapters::detail

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_CREATIVE_CONTENT_READER_H_
