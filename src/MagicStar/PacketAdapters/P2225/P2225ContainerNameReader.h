#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_CONTAINER_NAME_READER_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_CONTAINER_NAME_READER_H_

#include <cstdint>
#include <optional>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

namespace magicstar::packet_adapters {

struct P2225FullContainerNameView {
  std::uint8_t name = 0;
  std::optional<std::uint32_t> dynamic_id;
  std::string_view raw_bytes;
};

namespace detail {

[[nodiscard]] inline std::optional<P2225FullContainerNameView>
ReadP2225FullContainerName(P2225InventoryCursor& cursor) {
  const auto start = cursor.offset();
  P2225FullContainerNameView parsed;
  parsed.name = cursor.byte();
  if (cursor.boolean()) {
    const auto bytes = cursor.take(4);
    if (!cursor.valid()) return std::nullopt;
    parsed.dynamic_id = wire::little32(bytes);
  }
  if (!cursor.valid()) return std::nullopt;
  parsed.raw_bytes = cursor.since(start);
  return parsed;
}

template <class Visitor>
[[nodiscard]] bool VisitP2225ContainerCleanup(P2225InventoryCursor& cursor,
                                               const Visitor& visitor) {
  const auto count = cursor.var32();
  if (!cursor.countFits(count, 2)) return false;
  for (std::uint32_t index = 0; index < count; ++index) {
    const auto container = ReadP2225FullContainerName(cursor);
    if (!container) return false;
    visitor(*container);
  }
  return cursor.finished();
}

}  // namespace detail
}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_CONTAINER_NAME_READER_H_
