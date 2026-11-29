#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_INVENTORY_SLOT_READER_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_INVENTORY_SLOT_READER_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225ContainerNameReader.h"

namespace magicstar::packet_adapters {

// All byte views borrow the input body. Header bytes end before the first item.
struct P2225InventorySlotView {
  std::uint8_t window_id = 0;
  std::string_view header_bytes;
  std::optional<P2225FullContainerNameView> container;

  // Keep native wire order so each target projects the same sequence.
  [[nodiscard]] std::span<const P2225ItemInstanceNewView> items() const {
    return std::span{items_}.first(item_count_);
  }

 private:
  friend bool ReadP2225InventorySlot(std::string_view body,
                                    P2225InventorySlotView& view);

  std::array<P2225ItemInstanceNewView, 2> items_{};
  std::size_t item_count_ = 0;
};

[[nodiscard]] inline bool ReadP2225InventorySlot(std::string_view body,
                                                 P2225InventorySlotView& view) {
  detail::P2225InventoryCursor cursor(body);
  P2225InventorySlotView parsed;
  // Both SDK versions model the window as varuint32; native packet 50 uses
  // uint8.
  parsed.window_id = cursor.byte();
  cursor.var32();
  if (cursor.boolean()) {
    parsed.container = detail::ReadP2225FullContainerName(cursor);
    if (!parsed.container) return false;
  }
  const auto has_storage = cursor.boolean();
  parsed.header_bytes = cursor.since(0);
  parsed.item_count_ = has_storage ? 2 : 1;
  for (auto& item : std::span{parsed.items_}.first(parsed.item_count_)) {
    if (!ReadP2225ItemInstanceNew(cursor, item)) return false;
  }
  if (!cursor.finished()) return false;
  view = parsed;
  return true;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_INVENTORY_SLOT_READER_H_
