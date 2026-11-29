#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_PLAYER_CHAT_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_PLAYER_CHAT_H_

#include <cstddef>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ValidateP2168PlayerChat(std::string_view body) {
  constexpr std::size_t kAuthorLimit = 256;
  constexpr std::size_t kMessageLimit = 65536;
  constexpr std::size_t kXuidLimit = 64;
  constexpr std::size_t kPlatformLimit = 256;
  // Localize, category, type, filtered-text presence and the five length prefixes.
  constexpr auto kBodyLimit = 4 + (2 + 3 + 1 + 2 + 3) + kAuthorLimit +
                              2 * kMessageLimit + kXuidLimit + kPlatformLimit;
  if (body.size() > kBodyLimit) return false;

  detail::P2225InventoryCursor cursor(body);
  constexpr unsigned kAuthoredMessage = 1;
  constexpr unsigned kChat = 1;
  cursor.boolean();  // BDS interprets Localize on the original chat frame.
  if (cursor.byte() != kAuthoredMessage || cursor.byte() != kChat) {
    return false;
  }
  const auto author = cursor.slice();
  const auto message = cursor.slice();
  const auto xuid = cursor.slice();
  const auto platform = cursor.slice();
  const auto filtered = cursor.boolean() ? cursor.slice() : std::string_view{};
  return cursor.finished() && author.size() <= kAuthorLimit &&
         !message.empty() && message.size() <= kMessageLimit &&
         xuid.size() <= kXuidLimit && platform.size() <= kPlatformLimit &&
         filtered.size() <= kMessageLimit;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_PLAYER_CHAT_H_
