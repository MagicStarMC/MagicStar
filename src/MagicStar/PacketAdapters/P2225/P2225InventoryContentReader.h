#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_INVENTORY_CONTENT_READER_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_INVENTORY_CONTENT_READER_H_

#include <bit>
#include <cstdint>

#include "MagicStar/PacketAdapters/P2225/P2225ContainerNameReader.h"

namespace magicstar::packet_adapters::detail {

inline std::uint32_t WidenP2225InventoryWindow(std::uint32_t window) {
  // Native ContainerID is a signed byte widened to an unsigned VarInt.
  const auto signed_window = std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(window));
  return static_cast<std::uint32_t>(static_cast<std::int32_t>(signed_window));
}

// Each visitor returns Converted to keep reading. A target may defer a
// conversion failure so the caller's end-of-body check can take precedence.
template <class Header, class Item, class Container>
[[nodiscard]] auto VisitP2225InventoryContent(
    P2225InventoryCursor& cursor, const Header& header, const Item& item,
    const Container& container) {
  const auto window = cursor.var32();
  const auto count = cursor.var32();
  using Status = decltype(header(window, count));
  if (!cursor.countFits(count, 8)) return Status::Malformed;
  if (const auto status = header(window, count); status != Status::Converted)
    return status;

  P2225ItemInstanceNewView item_view;
  for (std::uint32_t index = 0; index < count; ++index) {
    if (!ReadP2225ItemInstanceNew(cursor, item_view)) return Status::Malformed;
    if (const auto status = item(item_view); status != Status::Converted)
      return status;
  }

  const auto container_name = ReadP2225FullContainerName(cursor);
  if (!container_name) return Status::Malformed;
  if (const auto status = container(*container_name);
      status != Status::Converted)
    return status;

  if (!ReadP2225ItemInstanceNew(cursor, item_view)) return Status::Malformed;
  return item(item_view);
}

}  // namespace magicstar::packet_adapters::detail

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_INVENTORY_CONTENT_READER_H_
