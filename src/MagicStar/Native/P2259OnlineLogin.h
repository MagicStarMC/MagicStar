#pragma once

#include "MagicStar/PacketAdapters/Common/LoginFrame.h"

namespace magicstar::native {

// The companion returns the one-based offset of the verified outer discriminator.
// A missing companion or failed verification leaves the original BDS request intact.
using VerifyOnlineLogin = int (*)(const char*, std::uint32_t);
inline VerifyOnlineLogin verifyOnlineLogin = nullptr;

inline int prepareOnlineLogin(std::string& frame, packet_adapters::LoginPrefix prefix,
                              VerifyOnlineLogin verify) {
    if (!verify || prefix.status != packet_adapters::LoginFrameStatus::Ready ||
        prefix.protocol_offset > frame.size() || frame.size() - prefix.protocol_offset < 4) return 0;
    auto offset = prefix.protocol_offset + 4;
    const auto size = packet_adapters::wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!size || *size != frame.size() - offset) return 0;
    const auto position = verify(frame.data() + offset, *size);
    if (position <= 0) return position;
    if (static_cast<std::uint32_t>(position) > *size || frame[offset + position - 1] != '2') return -1;
    // Request full native validation. No authenticated identity is installed by the adapter.
    frame[offset + position - 1] = '0';
    return 1;
}

} // namespace magicstar::native
