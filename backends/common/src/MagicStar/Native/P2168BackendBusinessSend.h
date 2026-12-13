#pragma once

#include "MagicStar/Runtime/IngressConnections.h"
#include "mc/network/LoopbackPacketSender.h"
#include "mc/network/NetworkIdentifierWithSubId.h"
#include "mc/network/NetworkSystem.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class BatchedNetworkPeer;

namespace magicstar {
namespace packet_adapters {
class P2168BackendBusinessPublication;
}

enum class P2168BackendPhase { Native, SettingsOnly, AwaitingLogin, Authenticating, Packs, Joining, Ready, Closing };

struct P2168BackendSendSelection {
    IngressSelection<BatchedNetworkPeer> connection;
    P2168BackendPhase phase = P2168BackendPhase::Native;
    std::shared_ptr<packet_adapters::P2168BackendBusinessPublication> publication;
    std::shared_ptr<const std::string> definitions;
    std::uint64_t announcedRuntimeId = 0;
};

namespace native {

using SingleSend = void (*)(NetworkSystem&, NetworkIdentifier const&, Packet const&, SubClientId);
using MultipleSendOrigin = decltype(&NetworkSystem::sendToMultiple);
using BroadcastOrigin = decltype(&LoopbackPacketSender::$sendToClients);

void sendP2168BusinessSingle(NetworkSystem&, NetworkIdentifier const&, Packet const&, SubClientId, SingleSend);
void sendP2168BusinessToMultiple(NetworkSystem&, std::vector<NetworkIdentifierWithSubId> const&, Packet const&,
                                 MultipleSendOrigin const&, SingleSend);
void broadcastP2168Business(LoopbackPacketSender&, std::vector<NetworkIdentifierWithSubId> const&, Packet const&,
                            BroadcastOrigin const&, SingleSend);

} // namespace native
} // namespace magicstar
