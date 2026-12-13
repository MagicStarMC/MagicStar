#pragma once

#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "MagicStar/Native/P1001BackendReceiveBoundary.h"
#include "MagicStar/Native/P1001BackendSendBoundary.h"
#include "MagicStar/Runtime/CallbackGate.h"

#include <vector>

class LoopbackPacketSender;
struct NetworkIdentifierWithSubId;

namespace magicstar {

class MagicStar;

namespace native {

struct P1001BackendWorldAssets {
    std::string client_start_game_definitions;
    std::string client_item_registry;

    std::string client_registry_sha256;
    P1001BlockProjection project_block;
    packet_adapters::P1001ExactBlockProjection exact_blocks{};
    std::string client_actor_identifiers{};

    [[nodiscard]] packet_adapters::P1001ReferenceWorldAssets reference() const {
        return {0, client_start_game_definitions, client_item_registry,
                {client_registry_sha256}, &exact_blocks, client_actor_identifiers};
    }
};

struct P1001OwnedBackend {
    P1001OwnedBackend(std::uint64_t generation, std::shared_ptr<const P1001BackendWorldAssets> assets)
        : session(generation), world(std::move(assets)) {}
    P1001BackendSession session;
    const std::shared_ptr<const P1001BackendWorldAssets> world;
};

enum class P1001Route { Native, Owned, Retired };

struct P1001BackendSelection {
    P1001Route route = P1001Route::Native;
    P1001ReceiveSelection connection{};
    std::shared_ptr<P1001OwnedBackend> owner{};
    std::thread::id level_thread{};
};

using P1001MultipleSendOrigin = decltype(&NetworkSystem::sendToMultiple);
using P1001BroadcastOrigin =
    void (LoopbackPacketSender::*)(const std::vector<NetworkIdentifierWithSubId>&, const Packet&);

[[nodiscard]] std::shared_ptr<BatchedNetworkPeer> findP1001NativePeer(NetworkSystem&, const NetworkIdentifier&);

NetworkPeer::DataStatus receiveP1001Backend(
    MagicStar& plugin, BatchedNetworkPeer& peer, std::string& frame,
    const std::shared_ptr<std::chrono::steady_clock::time_point>& timepoint,
    const IngressReceiveOrigin& origin, const CallbackGate::Lease& callback);

void sendP1001BackendSingle(
    NetworkSystem&, const NetworkIdentifier&, const Packet&, SubClientId, P1001SingleSendOrigin);
void sendP1001BackendMultiple(
    NetworkSystem&, const std::vector<NetworkIdentifierWithSubId>&, const Packet&,
    const P1001MultipleSendOrigin&, P1001SingleSendOrigin);
void broadcastP1001Backend(
    LoopbackPacketSender&, const std::vector<NetworkIdentifierWithSubId>&, const Packet&,
    const P1001BroadcastOrigin&, P1001SingleSendOrigin);

} // namespace native
} // namespace magicstar
