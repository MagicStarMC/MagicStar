#pragma once

#include "MagicStar/Native/NetworkHookEntrypoints.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
namespace magicstar::native {

struct PacketSend {
    NetworkSystem& network;
    SingleSend sendOriginal;

    void operator()(NetworkIdentifier const& source, Packet const& packet, SubClientId recipientSubId) const {
        sendOriginal(network, source, packet, recipientSubId);
    }
};

} // namespace magicstar::native
#endif
