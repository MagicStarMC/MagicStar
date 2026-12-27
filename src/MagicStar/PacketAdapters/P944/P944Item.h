#ifndef MAGICSTAR_PACKET_ADAPTERS_P944_ITEM_H_
#define MAGICSTAR_PACKET_ADAPTERS_P944_ITEM_H_

#include <array>
#include <bit>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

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

struct P121SplitBlockItem {
  std::string_view sourceName;
  std::int16_t sourceId;
  std::int16_t targetId;
  std::uint32_t targetBlock;
};

// In BDS 1.21.0 the variants share the ordinary sand and dirt item IDs.
// Metadata is zero for both; the block state distinguishes the variant.
inline constexpr std::array kP121SplitBlockItems{
    P121SplitBlockItem{"minecraft:red_sand", -949, 12, 0xa6ca8193U},
    P121SplitBlockItem{"minecraft:coarse_dirt", -962, 3, 0x4bda7708U},
};

[[nodiscard]] constexpr bool P121UsesSharedBlockItemIds(int protocol) {
  return protocol == 685 || protocol == 686;
}

[[nodiscard]] inline const P121SplitBlockItem* FindP121SplitBlockItem(
    int protocol, std::int16_t targetId, std::uint32_t metadata, std::uint32_t targetBlock) {
  if (!P121UsesSharedBlockItemIds(protocol) || metadata != 0) return nullptr;
  for (const auto& row : kP121SplitBlockItems)
    if (row.targetId == targetId && row.targetBlock == targetBlock) return &row;
  return nullptr;
}

struct P944ItemWireIdentity {
  std::int16_t id;
  std::uint32_t block;
};

// A terrain display substitute cannot identify an inventory item.
[[nodiscard]] inline std::optional<P944ItemWireIdentity> ProjectP944ItemIdentity(
    const P2225ItemInstanceNewView& item, const P944ItemBinding* binding) {
  if (item.item_id == 0) return IsP944EmptyItem(item) ? std::optional(P944ItemWireIdentity{0, 0}) : std::nullopt;
  if (!binding) return std::nullopt;
  const auto protocol = binding->protocol();
  const auto block = item.block_network_id == 0
      ? std::optional<std::uint32_t>{0} : SelectLegacyBlockProjector(protocol)(item.block_network_id);
  if (!block) return std::nullopt;
  if (const auto name = binding->FindName(item.item_id); name && *name != "minecraft:air")
    return P944ItemWireIdentity{*binding->TargetId(item.item_id), *block};
  if (P121UsesSharedBlockItemIds(protocol) && item.metadata == 0) {
    for (const auto& row : kP121SplitBlockItems)
      if (row.sourceId == item.item_id && row.targetBlock == *block)
        return P944ItemWireIdentity{row.targetId, *block};
  }
  return std::nullopt;
}

[[nodiscard]] inline bool NeedsP121LeafLitterDisplay(const P2225ItemInstanceNewView& item, int protocol) {
  return (protocol >= 685 && protocol <= 776) && item.item_id == -1026 &&
         item.metadata == 0 && item.block_network_id == 2202755068U && item.count > 0 && item.count <= 64;
}

[[nodiscard]] inline std::optional<std::string> WriteP944ItemInstance(
    const P2225ItemInstanceNewView& item, const P944ItemBinding* binding) {
  auto identity = ProjectP944ItemIdentity(item, binding);
  // These clients lack leaf litter. Keep its native stack ID and count visible without
  // registering an inverse alias or turning the terrain's air substitute into an item.
  if (!identity && binding && NeedsP121LeafLitterDisplay(item, binding->protocol())) {
    const auto unknown = binding->TargetId(-305); // minecraft:unknown
    if (unknown) identity = P944ItemWireIdentity{*unknown, 0xfffffffeU};
  }
  if (!identity) return std::nullopt;
  std::string encoded;
  AppendP944Signed(encoded, identity->id);
  if (item.item_id == 0) return encoded;
  encoded.append(item.count_bytes);
  encoded.append(item.metadata_bytes);
  encoded.push_back(static_cast<char>(item.has_stack_network_id));
  encoded.append(item.stack_network_id_bytes);
  AppendP944Signed(encoded, std::bit_cast<std::int32_t>(identity->block));
  encoded.append(item.user_data_bytes);
  return encoded;
}

[[nodiscard]] inline std::optional<std::string> WriteP944Item(
    const P2225ItemInstanceNewView& item, const P944ItemBinding* binding) {
  const auto identity = ProjectP944ItemIdentity(item, binding);
  if (!identity) return std::nullopt;
  std::string encoded;
  AppendP944Signed(encoded, identity->id);
  if (item.item_id == 0) return encoded;
  encoded.append(item.count_bytes);
  encoded.append(item.metadata_bytes);
  AppendP944Signed(encoded, std::bit_cast<std::int32_t>(identity->block));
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
