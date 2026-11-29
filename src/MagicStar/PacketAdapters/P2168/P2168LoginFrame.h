#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_LOGIN_FRAME_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_LOGIN_FRAME_H_

#include "MagicStar/PacketAdapters/Common/LoginFrame.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline LoginPrefix InspectP2168LoginPrefix(
    std::string_view frame) {
  return InspectLoginPrefix(frame, 2168);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_LOGIN_FRAME_H_
