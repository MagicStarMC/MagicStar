#pragma once

#include <functional>
#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"
#include "MagicStar/PacketAdapters/P975/P975BlockProjection.h"

namespace magicstar::packet_adapters {
struct P975NativeItem {
  std::int16_t item_id = 0;
  std::uint32_t block_network_id = 0;
};
struct P975ItemResolvers {
  std::function<std::optional<std::int16_t>(std::int16_t, std::uint32_t)> target_item;
  // Split items may need the old block state to disambiguate their shared ID.
  // The writer still verifies that it matches the resolved native item.
  std::function<std::optional<P975NativeItem>(std::int16_t, std::uint32_t, std::uint32_t)> native_item;
};

namespace detail {
inline void P975Signed32(P2225InventoryWriter& writer, std::int32_t value) {
  auto bits = std::bit_cast<std::uint32_t>(value);
  writer.var32((bits << 1) ^ (0U - (bits >> 31)));
}
inline void P975Fixed16(P2225InventoryWriter& writer, std::int16_t value) {
  auto bits = std::bit_cast<std::uint16_t>(value);
  char bytes[]{static_cast<char>(bits), static_cast<char>(bits >> 8)};
  writer.append(std::string_view(bytes, 2));
}
// The legacy air form has no count, stack ID, block ID, or user-data suffix.
inline bool ReadP975LegacyItem(P2225InventoryCursor& cursor,
                               P2225ItemInstanceNewView& item) {
  auto id = cursor.signed32();
  if (!cursor.valid() || id < -32768 || id > 32767) return false;
  item = {};
  item.item_id = static_cast<std::int16_t>(id);
  if (id == 0) return true;
  auto start = cursor.offset();
  item.count = ReadP2225ItemFixed16(cursor);
  item.count_bytes = cursor.since(start);
  start = cursor.offset();
  item.metadata = cursor.var32();
  item.metadata_bytes = cursor.since(start);
  item.has_stack_network_id = cursor.boolean();
  start = cursor.offset();
  if (item.has_stack_network_id) item.stack_network_id = cursor.signed32();
  item.stack_network_id_bytes = cursor.since(start);
  item.block_network_id = std::bit_cast<std::uint32_t>(cursor.signed32());
  start = cursor.offset();
  item.user_data = cursor.slice();
  item.user_data_bytes = cursor.since(start);
  return cursor.valid();
}
inline bool ReadP975NetworkItem(P2225InventoryCursor& cursor,
                                P2225ItemInstanceNewView& item) {
  item = {};
  item.item_id = std::bit_cast<std::int16_t>(ReadP2225ItemFixed16(cursor));
  auto start = cursor.offset();
  item.count = ReadP2225ItemFixed16(cursor);
  item.count_bytes = cursor.since(start);
  start = cursor.offset();
  item.metadata = cursor.var32();
  item.metadata_bytes = cursor.since(start);
  item.has_stack_network_id = cursor.boolean();
  if (item.has_stack_network_id && cursor.var32() != 0) return false;
  start = cursor.offset();
  if (item.has_stack_network_id) item.stack_network_id = cursor.signed32();
  item.stack_network_id_bytes = cursor.since(start);
  item.block_network_id = cursor.var32();
  start = cursor.offset();
  item.user_data = cursor.slice();
  item.user_data_bytes = cursor.since(start);
  return cursor.valid();
}
struct P975LegacyItemEncoding {
  static constexpr bool short_air = true;
  static void id(P2225InventoryWriter& writer, std::int16_t value) { P975Signed32(writer, value); }
  static void stack_id_prefix(P2225InventoryWriter&) {}
  static void block(P2225InventoryWriter& writer, std::uint32_t value) { P975Signed32(writer, std::bit_cast<std::int32_t>(value)); }
};
struct P975NetworkItemEncoding {
  static constexpr bool short_air = false;
  static void id(P2225InventoryWriter& writer, std::int16_t value) { P975Fixed16(writer, value); }
  static void stack_id_prefix(P2225InventoryWriter& writer) { writer.zero(); }
  static void block(P2225InventoryWriter& writer, std::uint32_t value) { writer.var32(value); }
};
template <typename Encoding>
inline void WriteP975Item(const P2225ItemInstanceNewView& item,
                          P2225InventoryWriter& writer,
                          const P975ItemResolvers& resolve) {
  auto id = item.item_id == 0 ? std::optional<std::int16_t>{0}
      : resolve.target_item ? resolve.target_item(item.item_id, item.metadata) : std::nullopt;
  auto block = item.block_network_id == 0 ? std::optional<std::uint32_t>{0}
      : ProjectP2225BlockNetworkIdToP975(item.block_network_id);
  if (!id || !block || (item.item_id != 0 && *id == 0)) writer.unsupported();
  Encoding::id(writer, id.value_or(0));
  if (Encoding::short_air && item.item_id == 0) {
    if (item.count || item.metadata || item.has_stack_network_id || item.block_network_id || !item.user_data.empty())
      writer.unsupported();
    return;
  }
  writer.append(item.count_bytes);
  writer.append(item.metadata_bytes);
  item.has_stack_network_id ? writer.one() : writer.zero();
  if (item.has_stack_network_id) {
    Encoding::stack_id_prefix(writer);
    writer.append(item.stack_network_id_bytes);
  }
  Encoding::block(writer, block.value_or(0));
  writer.append(item.user_data_bytes);
}
template <typename Encoding>
inline void WriteP975DisplayItem(const P2225ItemInstanceNewView& item, P2225InventoryWriter& writer,
                                const P975ItemResolvers& resolve) {
  P2225InventoryWriter slot;
  WriteP975Item<Encoding>(item, slot, resolve);
  std::string bytes;
  const auto status = slot.finish(bytes);
  if (status == P2225InventoryConversionStatus::Converted) writer.append(bytes);
  else if (status == P2225InventoryConversionStatus::Unsupported && item.item_id != 0) {
    if constexpr (Encoding::short_air) writer.zero();
    else writer.append(kEmptyNetworkItem);
  } else writer.unsupported();
}
inline void WriteP2225ItemFromP975(const P2225ItemInstanceNewView& item,
                                  P2225InventoryWriter& writer,
                                  const P975ItemResolvers& resolve,
                                  decltype(&ProjectP2225BlockNetworkIdToP975) projectBlock =
                                      ProjectP2225BlockNetworkIdToP975) {
  auto native = item.item_id == 0 ? std::optional<P975NativeItem>{P975NativeItem{}}
      : resolve.native_item ? resolve.native_item(item.item_id, item.metadata, item.block_network_id) : std::nullopt;
  if (!native || (item.item_id != 0 && native->item_id == 0)) writer.unsupported();
  std::uint32_t block = 0;
  if (item.block_network_id != 0) {
    auto projected = native ? projectBlock(native->block_network_id) : std::nullopt;
    if (!projected || *projected != item.block_network_id) writer.unsupported();
    else block = native->block_network_id;
  }
  P975Fixed16(writer, native ? native->item_id : 0);
  if (item.item_id == 0 && item.count_bytes.empty()) {
    writer.append(std::string_view("\0\0\0\0\0\0", 6));
    return;
  }
  writer.append(item.count_bytes);
  writer.append(item.metadata_bytes);
  item.has_stack_network_id ? writer.one() : writer.zero();
  writer.append(item.stack_network_id_bytes);
  writer.var32(block);
  writer.append(item.user_data_bytes);
}
} // namespace detail
} // namespace magicstar::packet_adapters
