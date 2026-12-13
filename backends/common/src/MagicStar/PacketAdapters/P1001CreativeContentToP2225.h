#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "MagicStar/PacketAdapters/P1001CatalogItemToP2225.h"

namespace magicstar::packet_adapters {

struct P1001PreparedCreativeContent;

class P1001CreativeCatalog {
 public:
  [[nodiscard]] const P1001CatalogItemIdentity* Find(std::uint32_t network_id) const {
    const auto entry = std::ranges::lower_bound(entries_, network_id, {}, &Entry::network_id);
    return entry != entries_.end() && entry->network_id == network_id ? &entry->item : nullptr;
  }

 private:
  struct Entry {
    std::uint32_t network_id;
    P1001CatalogItemIdentity item;
  };

  P1001CreativeCatalog() = default;
  friend P2225InventoryConversionStatus PrepareP1001CreativeContentToP2225(
      std::string_view, P1001PreparedCreativeContent&, const P1001ToP2225ItemBinding&,
      const P1001ExactBlockProjection*);

  std::vector<Entry> entries_;
};

struct P1001PreparedCreativeContent {
  std::string body;
  std::shared_ptr<const P1001CreativeCatalog> catalog;
};

[[nodiscard]] inline P2225InventoryConversionStatus PrepareP1001CreativeContentToP2225(
    std::string_view body, P1001PreparedCreativeContent& output, const P1001ToP2225ItemBinding& binding,
    const P1001ExactBlockProjection* exact_blocks = nullptr) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;

  detail::P2225InventoryCursor cursor(body);
  detail::P2225InventoryWriter writer;
  const auto group_count = cursor.var32();
  if (!cursor.countFits(group_count, 6)) return Status::Malformed;
  writer.var32(group_count);
  for (std::uint32_t index = 0; index < group_count; ++index) {
    const auto category_bytes = cursor.take(4);
    const auto name_start = cursor.offset();
    cursor.slice();
    if (!cursor.valid()) return Status::Malformed;
    if (wire::little32(category_bytes) > 6) writer.unsupported();
    writer.append(category_bytes.substr(0, 1));
    writer.append(cursor.since(name_start));
    if (!detail::AppendP1001CatalogItemForP2225(cursor, writer, binding, exact_blocks))
      return Status::Malformed;
  }

  const auto entry_count = cursor.var32();
  if (!cursor.countFits(entry_count, 3)) return Status::Malformed;
  writer.var32(entry_count);
  // Creative requests refer to the published IDs. Preserve them even when
  // they are sparse or zero, and reject directories with ambiguous handles.
  std::shared_ptr<P1001CreativeCatalog> catalog(new P1001CreativeCatalog);
  catalog->entries_.reserve(entry_count);
  for (std::uint32_t index = 0; index < entry_count; ++index) {
    const auto creative_id = cursor.var32();
    auto& entry = catalog->entries_.emplace_back(P1001CreativeCatalog::Entry{creative_id, {}});
    writer.var32(creative_id);
    if (!detail::AppendP1001CatalogItemForP2225(cursor, writer, binding, exact_blocks, &entry.item))
      return Status::Malformed;
    const auto group_index = cursor.var32();
    if (!cursor.valid() || group_index >= group_count) return Status::Malformed;
    writer.var32(group_index);
  }
  if (!cursor.finished()) return Status::Malformed;
  std::ranges::sort(catalog->entries_, {}, &P1001CreativeCatalog::Entry::network_id);
  if (std::ranges::adjacent_find(catalog->entries_, {}, &P1001CreativeCatalog::Entry::network_id) !=
      catalog->entries_.end()) return Status::Malformed;

  std::string converted;
  const auto status = writer.finish(converted);
  if (status == Status::Converted) output = {std::move(converted), std::move(catalog)};
  return status;
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP1001CreativeContentToP2225(
    std::string_view body, std::string& output, const P1001ToP2225ItemBinding& binding,
    const P1001ExactBlockProjection* exact_blocks = nullptr) {
  P1001PreparedCreativeContent prepared;
  const auto status = PrepareP1001CreativeContentToP2225(body, prepared, binding, exact_blocks);
  if (status == P2225InventoryConversionStatus::Converted) output.swap(prepared.body);
  return status;
}

}  // namespace magicstar::packet_adapters
