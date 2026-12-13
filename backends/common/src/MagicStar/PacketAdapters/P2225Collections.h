#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"

namespace magicstar::packet_adapters {

struct P2225EmoteList {
  std::uint64_t runtime_id;
  std::uint32_t emote_count;
};

[[nodiscard]] inline std::optional<P2225EmoteList> ReadP2225EmoteList(std::string_view body) {
  detail::PacketCursor cursor(body);
  const auto runtime_id = cursor.var64();
  constexpr std::size_t kUuidBytes = 16;
  const auto count = cursor.count(cursor.var32(), kUuidBytes);
  cursor.skip(static_cast<std::size_t>(count) * kUuidBytes);
  if (!cursor.finished()) return std::nullopt;
  return P2225EmoteList{runtime_id, count};
}

[[nodiscard]] inline std::optional<std::uint32_t> ReadP2225FogStackCount(std::string_view body) {
  detail::PacketCursor cursor(body);
  const auto count = cursor.count(cursor.var32(), 1);
  for (std::uint32_t i = 0; i < count && cursor.valid(); ++i) cursor.string();
  if (!cursor.finished()) return std::nullopt;
  return count;
}

}  // namespace magicstar::packet_adapters
