#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_LEVEL_EVENT_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_LEVEL_EVENT_H_

#include "MagicStar/PacketAdapters/P2168/P2168BlockProjection.h"
#include "MagicStar/PacketAdapters/P2168/P2168ItemBinding.h"
#include "MagicStar/PacketAdapters/P2225/P2225LegacyLevelEvent.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline LegacyLevelEventStatus ConvertP2225LevelEventToP2168(
    std::string_view body, std::string& output, const P2168ItemBinding* binding = nullptr) {
  return detail::ConvertP2225LevelEventBody(body, output, ProjectP2225BlockNetworkIdToP2168,
      [binding](std::int16_t id) -> std::optional<std::int16_t> {
          return binding && binding->FindName(id) ? std::optional{id} : std::nullopt;
      });
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_LEVEL_EVENT_H_
