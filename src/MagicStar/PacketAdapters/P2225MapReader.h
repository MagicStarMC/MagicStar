#pragma once

#include "MagicStar/Common/PacketCursor.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace magicstar::packet_adapters::detail {

enum class P2225MapReadStatus { Valid, Malformed, Unsupported, TooLarge };

template <typename AcceptObject, typename MarkerAt>
[[nodiscard]] inline P2225MapReadStatus ReadP2225Map(
    std::string_view body, AcceptObject accept_object, MarkerAt marker_at) {
  // Local inspection budget, independent of the map's texture dimensions.
  constexpr std::size_t kBodyBudget = 8U * 1024U * 1024U;
  if (body.size() > kBodyBudget) return P2225MapReadStatus::TooLarge;

  PacketCursor cursor(body);
  cursor.var64();
  cursor.byte();
  cursor.boolean();
  cursor.vars(3);
  if (cursor.boolean()) {
    const auto count = cursor.count(cursor.var32(), 1);
    for (std::uint32_t i = 0; i < count && cursor.valid(); ++i) cursor.var64();
  }
  if (cursor.boolean()) cursor.byte();
  bool supported = true;
  if (cursor.boolean()) {
    const auto count = cursor.count(cursor.var32(), 6);
    for (std::uint32_t i = 0; i < count && cursor.valid(); ++i) {
      const auto type = cursor.little32();
      // Other=2 is supported by both native versions, despite the Go enum.
      const auto entity_id = cursor.boolean();
      if (entity_id) cursor.var64();
      const auto block_position = cursor.boolean();
      if (block_position) cursor.vars(3);
      supported = type <= 2 && accept_object(type, entity_id, block_position) && supported;
    }
  }
  if (cursor.boolean()) {
    const auto count = cursor.count(cursor.var32(), 9);
    for (std::uint32_t i = 0; i < count && cursor.valid(); ++i) {
      const auto offset = cursor.offset();
      const auto marker = cursor.byte();
      supported = marker <= 29 && supported;
      marker_at(marker, offset);
      cursor.skip(3);  // Rotation and signed pixel offsets retain their bits.
      cursor.string();
      cursor.skip(4);
    }
  }
  for (unsigned field = 0; field < 4; ++field) {
    if (cursor.boolean()) cursor.signed32();
  }
  if (cursor.boolean()) {
    const auto count = cursor.count(cursor.var32(), 4);
    cursor.skip(static_cast<std::size_t>(count) * 4);
  }
  if (!cursor.finished()) return P2225MapReadStatus::Malformed;
  if (!supported) return P2225MapReadStatus::Unsupported;

  return P2225MapReadStatus::Valid;
}

} // namespace magicstar::packet_adapters::detail
