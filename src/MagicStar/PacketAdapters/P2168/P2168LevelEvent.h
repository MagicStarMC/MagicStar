#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_LEVEL_EVENT_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_LEVEL_EVENT_H_

#include "MagicStar/PacketAdapters/P2168/P2168BlockProjection.h"
#include "MagicStar/PacketAdapters/P2225/P2225LegacyLevelEvent.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline LegacyLevelEventStatus ConvertP2225LevelEventToP2168(
    std::string_view body, std::string& output) {
  return detail::ConvertP2225LevelEventBody<ProjectP2225BlockNetworkIdToP2168>(body, output);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_LEVEL_EVENT_H_
