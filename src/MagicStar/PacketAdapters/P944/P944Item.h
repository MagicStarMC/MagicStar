#ifndef MAGICSTAR_PACKET_ADAPTERS_P944_ITEM_H_
#define MAGICSTAR_PACKET_ADAPTERS_P944_ITEM_H_

#include <bit>
#include <limits>
#include <optional>
#include <string>

#include "MagicStar/PacketAdapters/P2225/P2225Item.h"
#include "MagicStar/PacketAdapters/P944/P944Registry.h"

namespace magicstar::packet_adapters::detail {

inline void AppendP944Signed(std::string& bytes, std::int32_t value) {
  const auto bits = std::bit_cast<std::uint32_t>(value);
  wire::appendVarUInt32(bytes, (bits << 1) ^ (0U - (bits >> 31)));
}

[[nodiscard]] inline bool IsP944EmptyItem(const P2225ItemInstanceNewView& item) {
  return item.item_id == 0 && item.count == 0 && item.metadata == 0 &&
         !item.has_stack_network_id && item.block_network_id == 0 && item.user_data.empty();
}

// IDs stay in the namespace of the catalogue advertised to this connection.
// A terrain display alias is deliberately insufficient evidence for an item.
[[nodiscard]] inline std::optional<std::uint32_t> P944ItemBlock(
    const P2225ItemInstanceNewView& item, const P944ItemBinding* binding) {
  if (item.item_id == 0) return IsP944EmptyItem(item) ? std::optional<std::uint32_t>{0} : std::nullopt;
  if (!binding) return std::nullopt;
  const auto name = binding->FindName(item.item_id);
  if (!name || *name == "minecraft:air") return std::nullopt;
  if (item.block_network_id == 0) return 0U;
  return binding->target() == Legacy924Or944::P924 ? ProjectP2225BlockToP924(item.block_network_id)
                                                 : ProjectP2225BlockToP944(item.block_network_id);
}

[[nodiscard]] inline std::optional<std::string> WriteP944ItemInstance(
    const P2225ItemInstanceNewView& item, const P944ItemBinding* binding) {
  const auto block = P944ItemBlock(item, binding);
  if (!block) return std::nullopt;
  std::string encoded;
  AppendP944Signed(encoded, item.item_id == 0 ? 0 : *binding->TargetId(item.item_id));
  if (item.item_id == 0) return encoded;
  encoded.append(item.count_bytes);
  encoded.append(item.metadata_bytes);
  encoded.push_back(static_cast<char>(item.has_stack_network_id));
  encoded.append(item.stack_network_id_bytes);
  AppendP944Signed(encoded, std::bit_cast<std::int32_t>(*block));
  encoded.append(item.user_data_bytes);
  return encoded;
}

[[nodiscard]] inline std::optional<std::string> WriteP944Item(
    const P2225ItemInstanceNewView& item, const P944ItemBinding* binding) {
  const auto block = P944ItemBlock(item, binding);
  if (!block) return std::nullopt;
  std::string encoded;
  AppendP944Signed(encoded, item.item_id == 0 ? 0 : *binding->TargetId(item.item_id));
  if (item.item_id == 0) return encoded;
  encoded.append(item.count_bytes);
  encoded.append(item.metadata_bytes);
  AppendP944Signed(encoded, std::bit_cast<std::int32_t>(*block));
  encoded.append(item.user_data_bytes);
  return encoded;
}

// Normalize the legacy prefix to the existing borrowed item view. Its raw and
// prefix bytes still belong to 944 and must never be forwarded as native bytes.
[[nodiscard]] inline bool ReadP944ItemPrefix(
    P2225InventoryCursor& cursor, P2225ItemInstanceNewView& parsed) {
  const auto id = cursor.signed32();
  if (!cursor.valid() || id < std::numeric_limits<std::int16_t>::min() ||
      id > std::numeric_limits<std::int16_t>::max()) return false;
  parsed.item_id = static_cast<std::int16_t>(id);
  if (id == 0) return true;
  auto start = cursor.offset();
  parsed.count = ReadP2225ItemFixed16(cursor);
  parsed.count_bytes = cursor.since(start);
  start = cursor.offset();
  parsed.metadata = cursor.var32();
  parsed.metadata_bytes = cursor.since(start);
  return cursor.valid();
}

[[nodiscard]] inline bool ReadP944ItemSuffix(
    P2225InventoryCursor& cursor, P2225ItemInstanceNewView& parsed) {
  auto start = cursor.offset();
  parsed.block_network_id = std::bit_cast<std::uint32_t>(cursor.signed32());
  parsed.block_network_id_bytes = cursor.since(start);
  start = cursor.offset();
  parsed.user_data = cursor.slice();
  parsed.user_data_bytes = cursor.since(start);
  return cursor.valid();
}

[[nodiscard]] inline bool ReadP944ItemInstance(
    P2225InventoryCursor& cursor, P2225ItemInstanceNewView& item) {
  const auto start = cursor.offset();
  P2225ItemInstanceNewView parsed;
  if (!ReadP944ItemPrefix(cursor, parsed)) return false;
  if (parsed.item_id != 0) {
    parsed.has_stack_network_id = cursor.boolean();
    parsed.prefix_bytes = cursor.since(start);
    const auto stack_start = cursor.offset();
    if (parsed.has_stack_network_id) parsed.stack_network_id = cursor.signed32();
    parsed.stack_network_id_bytes = cursor.since(stack_start);
    if (!ReadP944ItemSuffix(cursor, parsed)) return false;
  }
  parsed.raw_bytes = cursor.since(start);
  item = parsed;
  return true;
}

[[nodiscard]] inline bool ReadP944Item(
    P2225InventoryCursor& cursor, P2225ItemInstanceNewView& item) {
  const auto start = cursor.offset();
  P2225ItemInstanceNewView parsed;
  if (!ReadP944ItemPrefix(cursor, parsed)) return false;
  parsed.prefix_bytes = cursor.since(start);
  if (parsed.item_id != 0 && !ReadP944ItemSuffix(cursor, parsed)) return false;
  parsed.raw_bytes = cursor.since(start);
  item = parsed;
  return true;
}

}  // namespace magicstar::packet_adapters::detail

#endif  // MAGICSTAR_PACKET_ADAPTERS_P944_ITEM_H_
