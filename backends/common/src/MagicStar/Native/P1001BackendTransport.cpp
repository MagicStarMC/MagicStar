#include "MagicStar/Native/P1001BackendTransport.h"

#include "MagicStar/MagicStar.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "ll/api/io/Logger.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/network/ClientNetworkSystem.h"
#include "mc/network/LoopbackPacketSender.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/NetworkIdentifierWithSubId.h"
#include "mc/network/Packet.h"
#include "mc/network/ServerNetworkSystem.h"
#include "mc/network/connection/DisconnectFailReason.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <variant>

namespace magicstar {

namespace {

using namespace packet_adapters::p1001_backend;
using DispatchStatus = packet_adapters::P1001BackendDispatchStatus;

static_assert(kBackendProtocol == backend::kProtocol);
static_assert(static_cast<unsigned>(MinecraftPacketIds::NetworkSettings) == kNetworkSettings);
static_assert(static_cast<unsigned>(MinecraftPacketIds::Login) == kLogin);
static_assert(static_cast<unsigned>(MinecraftPacketIds::ServerToClientHandshake) == kServerHandshake);
static_assert(static_cast<unsigned>(MinecraftPacketIds::ClientToServerHandshake) == kClientHandshake);
static_assert(static_cast<unsigned>(MinecraftPacketIds::PlayStatus) == kPlayStatus);
static_assert(static_cast<unsigned>(MinecraftPacketIds::Disconnect) == kDisconnect);
static_assert(static_cast<unsigned>(MinecraftPacketIds::Ping) == kNetworkStackLatency);
static_assert(static_cast<int>(Connection::DisconnectFailReason::EditorJoinIntentPolicyFailure) ==
              kLastDisconnectReason);

// Report at most once for each bootstrap packet and direction per process.
// No wire data, identifiers, connection tokens or authentication details.
void logBootstrapRejection(MagicStar& plugin, bool egress, std::uint32_t id, DispatchStatus status) noexcept {
    switch (id) {
    case kNetworkSettings: case kLogin: case kServerHandshake: case kClientHandshake:
    case kPlayStatus: case kDisconnect: case kPackInfo: case kPackStack: case kPackResponse:
    case kStartGame: case kItemRegistry: case kAvailableActorIdentifiers: case kBiomeDefinitionList:
    case kDimensionData: case kLevelChunk: case kSubChunk: case kSubChunkRequest: case kRespawn:
        break;
    default: return;
    }
    static std::array<std::atomic_flag, (kDimensionData + 1U) * 2U> logged{};
    if (id > kDimensionData) return;
    auto& seen = logged[id * 2U + static_cast<unsigned>(egress)];
    if (seen.test(std::memory_order_relaxed) || seen.test_and_set(std::memory_order_relaxed)) return;
    try {
        plugin.getSelf().getLogger().warn("MagicStar p1001_backend stage={}_rejected id={} status={}",
                                         egress ? "egress" : "ingress", id, static_cast<int>(status));
    } catch (...) {}
}

} // namespace

namespace native {

std::shared_ptr<BatchedNetworkPeer> findP1001NativePeer(NetworkSystem& network, const NetworkIdentifier& source) {
    std::scoped_lock lock(*network.mConnectionsMutex);
    const auto* connection = network.getConnectionFromId(source);
    return connection ? connection->mBatchedPeer.lock() : nullptr;
}

} // namespace native

native::P1001BackendSelection MagicStar::captureP1001Ingress(const BatchedNetworkPeer* peer) noexcept {
    using enum native::P1001Route;
    try {
        std::scoped_lock lock(mIngressMutex);
        const auto* record = mIngressConnections.findPeer(peer);
        if (!record || !record->p1001_backend) return {};
        native::P1001ReceiveSelection selection{
            record->protocol, record->sequence, IngressLedger::retain(peer, *record), record->identity};
        if (!selection.peer || mIngressConnections.findUnique(selection) != record) return {Retired};
        return {Owned, std::move(selection), record->p1001_backend, mP1001LevelThread};
    } catch (...) {
        return {Retired};
    }
}

native::P1001BackendSelection MagicStar::selectP1001Recipient(
    NetworkSystem& network, const NetworkIdentifier& recipient) noexcept {
    using enum native::P1001Route;
    try {
        const auto identity = native::sessionIdentity(recipient);
        native::P1001BackendSelection selected;
        {
            std::scoped_lock lock(mIngressMutex);
            const auto locate = mIngressConnections.findIdentity(identity);
            if (locate.status == IngressIdentityStatus::Collision) {
                const auto native_only = mIngressConnections.visitIdentity(
                    identity, [](const auto*, const IngressRecord& record) { return !record.p1001_backend; });
                return {native_only ? Native : Retired};
            }
            if (!locate.record || !locate.record->p1001_backend) return {};
            const auto& record = *locate.record;
            auto peer = IngressLedger::retain(locate.address, record);
            if (!peer) return {Retired};
            selected = {Owned, {record.protocol, record.sequence, std::move(peer), identity},
                        record.p1001_backend, mP1001LevelThread};
        }
        if (!SameIngressPeer(native::findP1001NativePeer(network, recipient), selected.connection.peer))
            return {Retired};
        return selected;
    } catch (...) {
        return {Retired};
    }
}

std::unique_lock<std::mutex> MagicStar::lockP1001BackendOwner(const native::P1001BackendSelection& selected) {
    std::unique_lock lock(mIngressMutex);
    if (!selected.owner || selected.connection.protocol != kClientProtocol ||
        mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active) return {};
    const auto* record = mIngressConnections.findUnique(selected.connection);
    if (!record || record->p1001_backend != selected.owner) return {};
    return lock;
}

std::unique_lock<std::mutex> MagicStar::lockCurrentP1001Backend(const native::P1001BackendSelection& selected) {
    auto lock = lockP1001BackendOwner(selected);
    const auto& identity = selected.connection.connection_identity;
    if (!lock || !mSessions.isAuthenticated(identity.ownerKey, identity.connectionToken, kClientProtocol)) return {};
    return lock;
}

DispatchStatus MagicStar::forwardP1001NativeBootstrap(
    const native::P1001BackendSelection& selected, std::uint32_t packet_id, std::string& frame) {
    if (!selected.owner) return DispatchStatus::Rejected;
    const auto& identity = selected.connection.connection_identity;
    const auto sequence = selected.connection.sequence;
    const auto header = packet_adapters::detail::ReadP1001PrimaryIngressHeader(frame);
    if (!header || header->packet_id != packet_id) return DispatchStatus::Malformed;
    // The login frame is fixed up in place after the session accepts it. Keep
    // the caller's bytes untouched if the ledger subsequently rejects it.
    if (frame.size() > packet_adapters::kLoginFrameBudget) return DispatchStatus::TooLarge;
    try {
        auto prepared = frame;
        std::unique_lock<std::mutex> commit;
        auto& session = selected.owner->session;
        const auto result = session.forwardNativeBootstrapPrimaryFrame(sequence, prepared, [&] {
            commit = lockP1001BackendOwner(selected);
            if (!commit) return false;
            const auto record = mSessions.lookup(identity.ownerKey);
            const auto state = packet_id == kLogin ? SessionState::Pending : SessionState::LoginForwarded;
            return record && record->protocol == kClientProtocol && record->connectionToken == identity.connectionToken &&
                   record->state == state;
        });
        if (result != DispatchStatus::Converted) return result;
        if (packet_id == kLogin && !mSessions.markLoginForwarded(identity.ownerKey, identity.connectionToken,
                                                                kClientProtocol)) {
            (void)session.close(sequence);
            return DispatchStatus::Rejected;
        }
        frame.swap(prepared);
        return DispatchStatus::Converted;
    } catch (...) {
        return DispatchStatus::Rejected;
    }
}

bool MagicStar::confirmP1001NativeControl(
    const native::P1001BackendSelection& selected, const P1001BackendDeliveryToken& token) {
    const auto current = lockP1001BackendOwner(selected);
    if (!current) return false;
    auto& session = selected.owner->session;
    if (!session.confirmEgress(token)) return false;

    const auto phase = session.phase();
    const auto& identity = selected.connection.connection_identity;
    if (phase == P1001BackendPhase::Closed) {
        (void)mSessions.markClosing(identity.ownerKey, identity.connectionToken);
    } else if (phase == P1001BackendPhase::PackInfo) {
        if (mSessions.markAuthenticated(identity.ownerKey, identity.connectionToken, kClientProtocol)) return true;
        (void)session.close(selected.connection.sequence);
        return false;
    }
    return true;
}

bool MagicStar::hasP1001OwnersLocked() {
    return !mIngressConnections.visitRecords([](const IngressRecord& record) { return !record.p1001_backend; });
}

std::size_t MagicStar::retireP1001OwnersLocked() {
    std::size_t count = 0;
    (void)mIngressConnections.visitRecords([&](IngressRecord& record) {
        ++count;
        if (record.p1001_backend) (void)record.p1001_backend->session.close(record.sequence);
        return true;
    });
    return count;
}

namespace native {

NetworkPeer::DataStatus receiveP1001Backend(
    MagicStar& plugin, BatchedNetworkPeer& peer, std::string& frame,
    const std::shared_ptr<std::chrono::steady_clock::time_point>& timepoint,
    const IngressReceiveOrigin& origin, const CallbackGate::Lease& callback) {
    using Status = NetworkPeer::DataStatus;
    using Dispatch = packet_adapters::P1001BackendDispatchStatus;
    using enum P1001Route;
    const auto selected = plugin.captureP1001Ingress(&peer);
    // The native read consumed the rejected frame. Bound the number of skips
    // so a single connection cannot monopolize this callback.
    for (unsigned consumed = 0; consumed < 16; ++consumed) {
        const auto status = (peer.*origin)(frame, timepoint);
        if (status != Status::HasData) return status;
        if (selected.route == Native) {
            if (plugin.captureP1001Ingress(&peer).route == Native) {
                if (callback) plugin.observeIngress(&peer, frame);
                return Status::HasData;
            }
            frame.clear();
            return Status::NoData;
        }
        if (selected.route == Retired || !callback) {
            frame.clear();
            return Status::NoData;
        }
        const auto header = packet_adapters::detail::ReadP1001PrimaryIngressHeader(frame);
        if (!header) {
            frame.clear();
            return Status::BrokenData;
        }
        const auto converted = header->packet_id == kLogin || header->packet_id == kClientHandshake
            ? plugin.forwardP1001NativeBootstrap(selected, header->packet_id, frame)
            : ReceiveP1001AuthenticatedBackendFrame(
                selected.owner->session, selected.connection, selected.level_thread,
                [&](const P1001ReceiveSelection&) { return plugin.lockCurrentP1001Backend(selected); }, frame,
                selected.owner->world ? &selected.owner->world->exact_blocks : nullptr);
        if (converted == Dispatch::Converted) return Status::HasData;
        logBootstrapRejection(plugin, false, header->packet_id, converted);
        frame.clear();
        if (converted == Dispatch::Malformed || converted == Dispatch::TooLarge) return Status::BrokenData;
        if (!plugin.lockP1001BackendOwner(selected)) return Status::NoData;
    }
    return Status::NoData;
}

namespace {

void SendNativeControl(MagicStar& plugin, NetworkSystem& network, const NetworkIdentifier& recipient,
                       const Packet& packet, std::uint32_t packet_id, SubClientId sub_id,
                       const P1001BackendSelection& selected, P1001SingleSendOrigin origin) {
    if (sub_id != SubClientId::PrimaryClient || packet.mSenderSubId != SubClientId::PrimaryClient) return;
    const auto& expected = selected.connection;
    auto& session = selected.owner->session;
    const auto native_peer_matches = [&] {
        return SameIngressPeer(findP1001NativePeer(network, recipient), expected.peer);
    };
    std::optional<P1001BackendDeliveryToken> token;
    try {
        BinaryStream canonical;
        packet.write(canonical);
        if (!native_peer_matches()) return;
        DispatchStatus status;
        {
            const auto current = plugin.lockP1001BackendOwner(selected);
            if (!current) return;
            status = session.prepareNativeControl(expected.sequence, packet_id, canonical.mBuffer, token);
        }
        if (status != DispatchStatus::Converted) {
            logBootstrapRejection(plugin, true, packet_id, status);
            return;
        }
        if (!native_peer_matches() || !plugin.lockP1001BackendOwner(selected)) {
            (void)session.cancelEgress(*token);
            return;
        }
        origin(network, recipient, packet, sub_id);
        if (native_peer_matches() && plugin.confirmP1001NativeControl(selected, *token)) return;
    } catch (...) {}
    if (token) (void)session.cancelEgress(*token);
}

void SendSelected(MagicStar& plugin, NetworkSystem& network, const NetworkIdentifier& recipient, const Packet& packet,
                  SubClientId sub_id, const P1001BackendSelection& selected, const CallbackGate::Lease& callback,
                  P1001SingleSendOrigin origin) {
    using enum P1001Route;
    if (selected.route == Native) {
        if (plugin.selectP1001Recipient(network, recipient).route == Native)
            origin(network, recipient, packet, sub_id);
        return;
    }
    if (selected.route == Retired || !callback) return;
    const auto packet_id = static_cast<std::uint32_t>(packet.getId());
    if (packet_id == kNetworkSettings || packet_id == kServerHandshake || packet_id == kDisconnect ||
        (packet_id == kPlayStatus && selected.owner->session.phase() < P1001BackendPhase::PackInfo)) {
        SendNativeControl(plugin, network, recipient, packet, packet_id, sub_id, selected, origin);
        return;
    }
    if (!selected.owner->world) return;
    const auto& world = *selected.owner->world;
    const auto status = SendP1001BackendPacket(
        selected.owner->session, selected.connection.sequence, network, recipient, packet, sub_id, world.reference(),
        world.project_block,
        [&](NetworkSystem& current_network, const NetworkIdentifier& current_recipient, std::uint64_t generation) {
            const auto& expected = selected.connection;
            if (generation != expected.sequence ||
                !SameIngressPeer(findP1001NativePeer(current_network, current_recipient), expected.peer))
                return std::unique_lock<std::mutex>{};
            return plugin.lockCurrentP1001Backend(selected);
        }, origin);
    if (status != DispatchStatus::Converted) logBootstrapRejection(plugin, true, packet_id, status);
}

template <class BulkSend>
void SendBulk(NetworkSystem& network, const std::vector<NetworkIdentifierWithSubId>& recipients, const Packet& packet,
              BulkSend&& origin, P1001SingleSendOrigin single_origin) {
    auto& plugin = MagicStar::getInstance();
    auto callback = plugin.enterNativeCallback();
    const auto is_native = [&](const NetworkIdentifierWithSubId& recipient) {
        return plugin.selectP1001Recipient(network, recipient.id).route == P1001Route::Native;
    };
    if (std::all_of(recipients.begin(), recipients.end(), is_native)) {
        origin(recipients, packet);
        return;
    }

    struct Target {
        NetworkIdentifierWithSubId recipient;
        P1001BackendSelection selected;
    };
    std::vector<Target> targets;
    try {
        targets.reserve(recipients.size());
        for (const auto& recipient : recipients)
            targets.push_back({recipient, plugin.selectP1001Recipient(network, recipient.id)});
    } catch (...) {
        return;
    }
    for (const auto& target : targets)
        SendSelected(plugin, network, target.recipient.id, packet, target.recipient.subClientId,
                     target.selected, callback, single_origin);
}

} // namespace

void sendP1001BackendSingle(NetworkSystem& network, const NetworkIdentifier& recipient, const Packet& packet,
                            SubClientId sub_id, P1001SingleSendOrigin origin) {
    auto& plugin = MagicStar::getInstance();
    auto callback = plugin.enterNativeCallback();
    SendSelected(plugin, network, recipient, packet, sub_id, plugin.selectP1001Recipient(network, recipient),
                 callback, origin);
}

void sendP1001BackendMultiple(NetworkSystem& network, const std::vector<NetworkIdentifierWithSubId>& recipients,
                            const Packet& packet, const P1001MultipleSendOrigin& origin,
                            P1001SingleSendOrigin single_origin) {
    SendBulk(network, recipients, packet, [&](const auto& targets, const Packet& source) {
        (network.*origin)(targets, source);
    }, single_origin);
}

void broadcastP1001Backend(LoopbackPacketSender& sender, const std::vector<NetworkIdentifierWithSubId>& recipients,
                           const Packet& packet, const P1001BroadcastOrigin& origin, P1001SingleSendOrigin single_origin) {
    auto& network = std::visit([](const auto& reference) -> NetworkSystem& { return reference.get(); },
                               static_cast<const ClientOrServerNetworkSystemRef::BaseT&>(sender.mNetwork.get()));
    SendBulk(network, recipients, packet, [&](const auto& targets, const Packet& source) {
        (sender.*origin)(targets, source);
    }, single_origin);
}

} // namespace native
} // namespace magicstar
