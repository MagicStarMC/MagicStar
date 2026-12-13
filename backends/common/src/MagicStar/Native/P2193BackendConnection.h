#pragma once

#include "MagicStar/PacketAdapters/P2193ResourcePacks.h"
#include "MagicStar/Runtime/IngressConnections.h"

#include <cstdint>
#include <memory>

class BatchedNetworkPeer;

namespace magicstar {
namespace packet_adapters {
class P2193BackendBusinessPublication;
class P2193PreparedBusinessEgress;
}

enum class P2193BackendConnectionPhase {
    Native, SettingsProbe, AwaitingLogin, Authenticating, Packs, Joining, Ready, Closing
};

struct P2193BackendSendSelection {
    IngressSelection<BatchedNetworkPeer> connection;
    P2193BackendConnectionPhase phase = P2193BackendConnectionPhase::Native;
    std::shared_ptr<packet_adapters::P2193BackendBusinessPublication> publication;
    std::uint64_t announcedRuntimeId = 0;
    std::uint64_t nativePlayerRuntimeId = 0;
};

// Mutated under the ingress ledger lock and retired with its native peer.
struct P2193BackendConnection {
    P2193BackendConnectionPhase phase = P2193BackendConnectionPhase::Native;
    packet_adapters::P2193ResourceExchange packs;
    std::shared_ptr<packet_adapters::P2193BackendBusinessPublication> publication;
    std::uint64_t announcedRuntimeId = 0;
    std::uint64_t nativePlayerRuntimeId = 0;
    bool settingsSent = false;
    bool spawnSent = false;
    bool initializationForwarded = false;
};

} // namespace magicstar
