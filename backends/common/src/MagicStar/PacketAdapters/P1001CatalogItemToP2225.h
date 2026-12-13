#pragma once

#include <bit>
#include <cstdint>
#include <string_view>

#include "MagicStar/PacketAdapters/P1001InventoryToP2225.h"

namespace magicstar::packet_adapters {

struct P1001CatalogItemIdentity {
  std::int32_t backend_id = 0;
  std::uint32_t aux = 0;
  std::uint32_t block_network_id = 0;
  std::uint16_t count = 0;
};

namespace detail {

inline void WriteP1001CatalogSigned32(P2225InventoryWriter& writer, std::int32_t value) {
  const auto bits = std::bit_cast<std::uint32_t>(value);
  writer.var32((bits << 1) ^ (0U - (bits >> 31)));
}

[[nodiscard]] inline bool AppendP1001CatalogItemForP2225(
    P2225InventoryCursor& cursor, P2225InventoryWriter& writer, const P1001ToP2225ItemBinding& binding,
    const P1001ExactBlockProjection* exact_blocks = nullptr, P1001CatalogItemIdentity* identity = nullptr,
    std::string_view* item_user_data = nullptr) {
  const auto source_id = cursor.signed32();
  if (!cursor.valid()) return false;
  if (source_id == 0) {
    // The legacy catalog stops at zero. The target Item also carries its empty fields.
    if (identity) *identity = {};
    if (item_user_data) *item_user_data = {};
    writer.append(std::string_view("\0\0\0\0\0\0", 6));
    return true;
  }
  const auto count_start = cursor.offset();
  const auto count = ReadP2225ItemFixed16(cursor);
  const auto aux = cursor.var32();
  const auto count_and_aux = cursor.since(count_start);
  const auto source_block = std::bit_cast<std::uint32_t>(cursor.signed32());
  const auto user_data_start = cursor.offset();
  const auto user_data = cursor.slice();
  if (!cursor.valid()) return false;

  const auto client_id = binding.ToClientItemId(source_id);
  if (!client_id) {
    writer.unsupported();
    return true;
  }
  const auto client_block = ProjectP1001ItemBlockForP2225(source_block, exact_blocks);
  if (!client_block) {
    writer.unsupported();
    return true;
  }
  WriteP1001CatalogSigned32(writer, *client_id);
  writer.append(count_and_aux);
  WriteP1001CatalogSigned32(writer, std::bit_cast<std::int32_t>(*client_block));
  writer.append(cursor.since(user_data_start));
  if (identity) *identity = {source_id, aux, source_block, count};
  if (item_user_data) *item_user_data = user_data;
  return true;
}

}  // namespace detail
}  // namespace magicstar::packet_adapters
