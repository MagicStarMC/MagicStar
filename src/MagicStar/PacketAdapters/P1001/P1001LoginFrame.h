#pragma once

#include "MagicStar/PacketAdapters/Common/LoginFrame.h"

namespace magicstar::packet_adapters {

using P1001LoginFrameStatus = LoginFrameStatus;

struct P1001LoginPrefix {
  P1001LoginFrameStatus status;
  std::size_t protocolOffset = 0;
};

// Inspect only framing and the outer version. ConnectionRequest stays opaque:
// native decoding and online authentication must receive its original bytes.
[[nodiscard]] inline P1001LoginPrefix inspectP1001LoginPrefix(
    std::string_view frame) {
  auto prefix = InspectLoginPrefix(frame, 1001);
  return {prefix.status, prefix.protocol_offset};
}

// The caller owns the unchanged frame and has committed its exact route to
// LoginPrepared after a Ready inspection. No request copy or allocation occurs.
inline void prepareNativeLoginVersion(std::string& frame,
                                      P1001LoginPrefix prefix) {
  SharedWriteLoginProtocolVersion(frame, {prefix.status, prefix.protocolOffset},
                                  975);
}

}  // namespace magicstar::packet_adapters
