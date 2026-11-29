#ifndef MAGICSTAR_PACKETADAPTERS_P2168_PLAYER_SKIN_H_
#define MAGICSTAR_PACKETADAPTERS_P2168_PLAYER_SKIN_H_

#include "MagicStar/PacketAdapters/P2225/P2225Roster.h"

namespace magicstar::packet_adapters {

enum class P2168PlayerSkinStatus { kConverted, kMalformed, kTooLarge };

namespace detail {

inline P2168PlayerSkinStatus FinishPlayerSkin(P2225RosterCursor& cursor,
                                              P2225RosterWriter& bytes,
                                              P2225RosterBudget& budget,
                                              std::string& output) {
  P2168SkinWriter skin(bytes);
  if (!ReadRosterSkinTail(cursor, skin))
    return P2168PlayerSkinStatus::kMalformed;
  bytes.text(cursor.slice());
  bytes.text(cursor.slice());
  if (!cursor.finished()) return P2168PlayerSkinStatus::kMalformed;
  if (budget.exceeded) return P2168PlayerSkinStatus::kTooLarge;
  auto converted = bytes.release();
  output.swap(converted);
  return P2168PlayerSkinStatus::kConverted;
}

}  // namespace detail

// The modern skin tail is shared with PlayerList. Input and output together
// consume the roster's local 8 MiB allowance, including the extra target field.
[[nodiscard]] inline P2168PlayerSkinStatus ConvertP2225PlayerSkinToP2168(
    std::string_view body, std::string& output) {
  if (body.size() > kP2225PlayerListBudget)
    return P2168PlayerSkinStatus::kTooLarge;
  detail::P2225RosterCursor cursor(body);
  detail::P2225RosterBudget budget{body.size()};
  detail::P2225RosterWriter bytes(budget);
  bytes.append(cursor.take(16));
  bytes.text(cursor.slice());
  // Standalone 2225 skin updates no longer carry a PlayFab identifier.
  bytes.text({});
  return detail::FinishPlayerSkin(cursor, bytes, budget, output);
}

[[nodiscard]] inline P2168PlayerSkinStatus ConvertP2168PlayerSkinToP2225(
    std::string_view body, std::string& output) {
  if (body.size() > kP2225PlayerListBudget)
    return P2168PlayerSkinStatus::kTooLarge;
  detail::P2225RosterCursor cursor(body);
  detail::P2225RosterBudget budget{body.size()};
  detail::P2225RosterWriter bytes(budget);
  bytes.append(cursor.take(16));
  bytes.text(cursor.slice());
  (void)cursor.slice();
  return detail::FinishPlayerSkin(cursor, bytes, budget, output);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKETADAPTERS_P2168_PLAYER_SKIN_H_
