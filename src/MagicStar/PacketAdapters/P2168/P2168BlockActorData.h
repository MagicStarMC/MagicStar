#ifndef MAGICSTAR_PACKETADAPTERS_P2168_BLOCK_ACTOR_DATA_H_
#define MAGICSTAR_PACKETADAPTERS_P2168_BLOCK_ACTOR_DATA_H_

#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"

namespace magicstar::packet_adapters {

// This is an inspection allowance, not a protocol size limit. Compound contents
// remain intact: arbitrary names must not be mistaken for registry references.
inline constexpr std::size_t kP2168BlockActorDataBudget = 8U * 1024U * 1024U;

[[nodiscard]] inline bool ValidateP2168BlockActorData(std::string_view body) {
  if (body.size() > kP2168BlockActorDataBudget) return false;
  detail::StartGameCursor cursor(body);
  for (unsigned axis = 0; axis < 3; ++axis) (void)cursor.signed32();
  return detail::ReadNetworkNbtCompound(cursor) && cursor.finished();
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKETADAPTERS_P2168_BLOCK_ACTOR_DATA_H_
