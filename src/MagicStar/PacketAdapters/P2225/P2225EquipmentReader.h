#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_EQUIPMENT_READER_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_EQUIPMENT_READER_H_

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

namespace magicstar::packet_adapters::detail {

enum class P2225EquipmentLayout { HeldItem, Armor };

// Only a remote actor's visual equipment may substitute an unrepresentable
// item. Before StartGame the recipient identity is unknown, so remain strict.
[[nodiscard]] inline bool IsRemoteEquipment(std::string_view body, std::uint64_t recipient) {
  if (!recipient) return false;
  std::size_t offset = 0;
  const auto actor = wire::readVarUInt<std::uint64_t>(body, offset);
  return actor && *actor != 0 && *actor != recipient;
}

// Visit fields in wire order so targets can report conversion failures at the
// current field or defer them until the full source body has been validated.
template <class Append, class Item>
[[nodiscard]] auto VisitP2225Equipment(
    std::string_view body, P2225EquipmentLayout layout, const Append& append,
    const Item& visit_item) {
  using Status = decltype(append(std::string_view{}));
  std::size_t runtime_end = 0;
  if (!wire::readVarUInt<std::uint64_t>(body, runtime_end))
    return Status::Malformed;
  if (const auto status = append(body.substr(0, runtime_end));
      status != Status::Converted)
    return status;

  P2225InventoryCursor cursor(body.substr(runtime_end));
  const auto item_count = layout == P2225EquipmentLayout::HeldItem ? 1 : 5;
  P2225ItemInstanceNewView item;
  for (int index = 0; index < item_count; ++index) {
    if (!ReadP2225ItemInstanceNew(cursor, item)) return Status::Malformed;
    if (const auto status = visit_item(item); status != Status::Converted)
      return status;
  }

  if (layout == P2225EquipmentLayout::HeldItem) {
    const auto slots = cursor.take(3);
    if (!cursor.valid()) return Status::Malformed;
    if (const auto status = append(slots); status != Status::Converted)
      return status;
  }
  return cursor.finished() ? Status::Converted : Status::Malformed;
}

}  // namespace magicstar::packet_adapters::detail

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_EQUIPMENT_READER_H_
