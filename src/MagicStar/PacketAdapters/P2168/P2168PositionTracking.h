#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_POSITION_TRACKING_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_POSITION_TRACKING_H_

#include <cstddef>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ValidateP2168PositionTrackingBroadcast(
    std::string_view body) {
  // This is a local inspection budget. Tracking IDs and record fields are not
  // actor identities or block/item registry references; retain their bytes.
  constexpr std::size_t kBodyBudget = 1024U * 1024U;
  if (body.size() > kBodyBudget) return false;
  detail::StartGameCursor cursor(body);
  const auto action = cursor.byte();
  cursor.signed32();
  return action <= 2 && detail::ReadNetworkNbtCompound(cursor) &&
         cursor.finished();
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_POSITION_TRACKING_H_
