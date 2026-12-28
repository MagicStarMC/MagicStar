#pragma once

#include "MagicStar/Native/DiagnosticEnvironment.h"
#include "mc/network/NetworkIdentifier.h"

namespace magicstar::native {

// Some dedicated servers ignore server-ip for the RakNet socket. The lab
// process additionally limits settings negotiation, including native peers.
// No endpoint from a Login payload participates in this check.
inline bool localWorldOnly() noexcept {
    static const bool local = DiagnosticRequested("MAGICSTAR_LOOPBACK_ONLY");
    return local;
}

inline bool acceptsWorldPeer(NetworkIdentifier const& source) noexcept {
    if (!localWorldOnly()) return true;
    if (source.mType != NetworkIdentifier::Type::RakNet) return false;
    try {
        auto address = source.getIPAndPort();
        return address.starts_with("127.0.0.1:") || address.starts_with("[::1]:") ||
               address.starts_with("[::ffff:127.0.0.1]:");
    } catch (...) {
        return false;
    }
}

} // namespace magicstar::native
