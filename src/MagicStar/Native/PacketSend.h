#pragma once

#include "MagicStar/Native/NetworkHookEntrypoints.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Runtime/IngressConnections.h"

namespace magicstar {
class MagicStar;
struct LatestConnectionSelection;
}
namespace magicstar::native {

[[nodiscard]] std::shared_ptr<BatchedNetworkPeer> CurrentBatchedPeer(NetworkSystem&, NetworkIdentifier const&);

struct PacketSend {
    NetworkSystem& network;
    SingleSend sendOriginal;
    NativeBroadcastPeer<BatchedNetworkPeer> originalRecipient{};

    [[nodiscard]] bool matchesRecipient(MagicStar&, NetworkIdentifier const&, Packet const&,
                                        SubClientId, LatestConnectionSelection const&) const noexcept;
    [[nodiscard]] bool sendCurrent(MagicStar&, NetworkIdentifier const&, Packet const&,
                                   SubClientId, LatestConnectionSelection const&) const;

    void operator()(NetworkIdentifier const& source, Packet const& packet, SubClientId recipientSubId) const {
        sendOriginal(network, source, packet, recipientSubId);
    }
};

} // namespace magicstar::native
#endif
