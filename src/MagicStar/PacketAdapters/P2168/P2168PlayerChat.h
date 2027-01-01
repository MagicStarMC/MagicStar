#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_PLAYER_CHAT_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_PLAYER_CHAT_H_

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

namespace magicstar::packet_adapters {

struct PlayerChatSender {
  std::string_view author;
  std::string_view xuid;
  std::size_t xuidOffset;
};

[[nodiscard]] inline std::optional<PlayerChatSender> ReadP2168PlayerChat(std::string_view body) {
  constexpr std::size_t kAuthorLimit = 256;
  constexpr std::size_t kMessageLimit = 65536;
  constexpr std::size_t kXuidLimit = 64;
  constexpr std::size_t kPlatformLimit = 256;
  // Localize, category, type, filtered-text presence and the five length prefixes.
  constexpr auto kBodyLimit = 4 + (2 + 3 + 1 + 2 + 3) + kAuthorLimit +
                              2 * kMessageLimit + kXuidLimit + kPlatformLimit;
  if (body.size() > kBodyLimit) return std::nullopt;

  detail::P2225InventoryCursor cursor(body);
  constexpr unsigned kAuthoredMessage = 1;
  constexpr unsigned kChat = 1;
  cursor.boolean();  // BDS interprets Localize on the original chat frame.
  if (cursor.byte() != kAuthoredMessage || cursor.byte() != kChat) {
    return std::nullopt;
  }
  const auto author = cursor.slice();
  const auto message = cursor.slice();
  const auto xuidOffset = cursor.offset();
  const auto xuid = cursor.slice();
  const auto platform = cursor.slice();
  const auto filtered = cursor.boolean() ? cursor.slice() : std::string_view{};
  if (!cursor.finished() || author.size() > kAuthorLimit || message.empty() ||
      message.size() > kMessageLimit || xuid.size() > kXuidLimit ||
      platform.size() > kPlatformLimit || filtered.size() > kMessageLimit) return std::nullopt;
  return PlayerChatSender{author, xuid, xuidOffset};
}

[[nodiscard]] inline bool ValidateP2168PlayerChat(std::string_view body) {
  return ReadP2168PlayerChat(body).has_value();
}

// Runs on the admitted 2225 frame. Keep all explicit identity claims intact
// for native validation, including any disagreement with the bound account.
inline void FillMissingOfflineChatXuid(std::string& frame, std::string_view author, std::string_view localXuid) {
  if (frame.empty() || frame.front() != '\x09' || author.empty() || localXuid.empty() ||
      localXuid.size() > 20 || localXuid.find_first_not_of("0123456789") != localXuid.npos) return;
  const auto sender = ReadP2168PlayerChat(std::string_view(frame).substr(1));
  if (!sender || sender->author != author || !sender->xuid.empty()) return;

  // A canonical empty string occupies exactly one byte. Preserve the
  // platform and optional filtered text after it, including their framing.
  std::string field(1, static_cast<char>(localXuid.size()));
  field.append(localXuid);
  frame.replace(1 + sender->xuidOffset, 1, field);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_PLAYER_CHAT_H_
