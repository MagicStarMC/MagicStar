#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "MagicStar/Native/NetworkIdentity.h"
#if MAGICSTAR_MANAGED_RAKNET_LAB
#    include "MagicStar/Native/ManagedRakLab.h"
#endif

#include "ll/api/mod/NativeMod.h"
#include "mc/network/connection/DisconnectFailReason.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "ll/api/service/Bedrock.h"
#    include "mc/network/NetworkConnection.h"
#    include "mc/network/NetworkSystem.h"
#    include "mc/network/RemoteConnector.h"
#    include "mc/network/ServerNetworkHandler.h"
#endif

#include <magic_enum/magic_enum.hpp>
#include <utility>

// The SDK includes disconnect reasons beyond magic_enum's default limit of 127.
template <>
struct magic_enum::customize::enum_range<Connection::DisconnectFailReason> {
    static constexpr int min = 0;
    static constexpr int max = static_cast<int>(Connection::DisconnectFailReason::MaxDisconnectFailReason) - 1;
};

namespace magicstar {

void MagicStar::RetireIngressIdentityLocked(SessionIdentity const& identity) {
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    (void)mProtocolRoutes.erase(identity.ownerKey, identity.connectionToken);
    mMovementProbe.erase(identity.ownerKey, identity.connectionToken);
    eraseRespawnBinding(identity);
#endif
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    mLatestMovementProbe.erase(identity.ownerKey, identity.connectionToken);
#endif
    (void)mSessions.erase(identity.ownerKey, identity.connectionToken);
}

void MagicStar::PurgeExpiredIngressLocked() {
    mIngressConnections.purgeExpired([this](SessionIdentity const& identity) {
        RetireIngressIdentityLocked(identity);
    });
}

void native::closeConnection(
    NetworkSystem& network,
    NetworkIdentifier const& source,
    Connection::DisconnectFailReason reason,
    std::string const& messageFromServer,
    std::string const& messageBodyOverride,
    bool skipDisconnectMessage,
    Json::Value const& sessionSummary,
    ConnectionCloseOrigin const& origin
) {
    auto& plugin = MagicStar::getInstance();
    auto callback = plugin.enterNativeCallback();
    [[maybe_unused]] const auto closing = plugin.BeginNativeClose(source, callback, reason);
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    struct FinishClose {
        MagicStar& plugin;
        IngressSelection<BatchedNetworkPeer> const& selection;
        ~FinishClose() { if (selection.peer) plugin.FinishNativeClose(selection); }
    } finish{plugin, closing};
#endif
    (network.*origin)(
        source,
        reason,
        messageFromServer,
        messageBodyOverride,
        skipDisconnectMessage,
        sessionSummary
    );
}

IngressSelection<BatchedNetworkPeer> MagicStar::BeginNativeClose(
    NetworkIdentifier const& source, CallbackGate::Lease const& callback, Connection::DisconnectFailReason reason
) noexcept {
    IngressSelection<BatchedNetworkPeer> closing;
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    if (!callback && !isStopping()) return closing;
#else
    if (!callback) return closing;
#endif
    try {
        auto identity = native::sessionIdentity(source);
        IngressLedger::RemovedSequences removed;
        std::optional<DisconnectDiagnostics::Sample> sample;
        {
            std::scoped_lock lock(mIngressMutex);
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
            if (isStopping()) PurgeExpiredIngressLocked();
#endif
            const auto found = mIngressConnections.findIdentity(identity);
            auto* record = found.record;
            if (record) sample = mDisconnectDiagnostics.close(*record, DisconnectDiagnostics::Clock::now());
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
            if (found.status == IngressIdentityStatus::Collision) return closing;
            if (record && (record->protocol == 1001 ||
                           OwnsLatestIngress(record->protocol, record->loginState))) {
                if (auto peer = IngressLedger::retain(found.address, *record)) {
                    closing = {record->protocol, record->sequence, std::move(peer), std::move(identity)};

                    // Native teardown may emit its last controls before it returns.
                    record->loginState = LatestLoginState::Closing;
                    record->p2168_p2259_recipes.close();
                    record->p975_recipes.close();
                    record->p944_recipes.close();
                    record->p2193_recipes.close();
                    record->p671_recipes.close();
                    (void)mSessions.markClosing(record->identity.ownerKey, record->identity.connectionToken);
                }
            }
#endif
            if (!closing.peer && callback) {
                // Admission shares this lock. Retire the identity before sweeping
                // other peers or allowing a replacement to register.
                RetireIngressIdentityLocked(identity);
                removed = mIngressConnections.eraseIdentity(identity);
                PurgeExpiredIngressLocked();
            }
        }
        if (sample) {
            const auto name = magic_enum::enum_name(reason);
            const auto transport = magic_enum::enum_name(source.mType);
            getSelf().getLogger().info(
                "MagicStar latest_login stage=connection_closed sequence={} protocol={} reason={} "
                "reason_name={} transport={} transport_name={} duration_ms={} tick_age_ms={} recent_tick_gap_ms={}",
                sample->sequence, sample->protocol, static_cast<int>(reason),
                name.empty() ? "Unrecognized" : name, static_cast<int>(source.mType),
                transport.empty() ? "Unrecognized" : transport, sample->durationMs, sample->tickAgeMs,
                sample->recentTickGapMs);
        }
        for (std::size_t index = 0; index < removed.count; ++index) {
            getSelf().getLogger().info("MagicStar ingress status=close sequence={}", removed.values[index]);
        }
    } catch (...) {
        // Local bookkeeping must leave the native disconnect callable.
    }
    return closing;
}

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
void MagicStar::MarkLatestClosing(IngressRecord& record,
                                  LatestConnectionSelection const& selected,
                                  std::optional<P2168DisconnectRoute> p2168Route) {
  if (record.loginState == LatestLoginState::Closing) return;
  // Disconnect scheduling can allocate. Invalidate an in-flight publication
  // before that step, keeping its slot occupied until the caller unwinds.
  if (record.pending_start_game) record.pending_start_game->cancelled = true;
  // Before admission, RequestNetworkSettings still owns the native version
  // rejection. Only schedule a disconnect once MagicStar has taken the route.
  if (UsesLegacyWorldIdentity(record.protocol) && record.loginState != LatestLoginState::None) {
    if (!p2168Route) {
      const auto session = mSessions.lookup(record.identity.ownerKey);
      p2168Route = session && session->protocol == record.protocol &&
                           session->connectionToken == record.identity.connectionToken &&
                           session->state == SessionState::Authenticated
                       ? P2168DisconnectRoute::Player : P2168DisconnectRoute::Transport;
    }
    mP2168Disconnects.push_back({selected.peer, selected.sequence, selected.connection_identity,
                                 record.disconnect_source, *p2168Route, record.protocol});
  }
  IngressLedger::rejectLogin(record, mSessions);
  record.pending_start_game.reset();
  record.p2168_p2259_recipes.close();
  record.p975_recipes.close();
  record.p944_recipes.close();
  record.p671_recipes.close();
  record.p2193_recipes.close();
}

IngressIdentityStatus MagicStar::CheckP2168DisconnectLocked(
    IngressSelection<BatchedNetworkPeer> const& expected) {
    if (mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active)
        return IngressIdentityStatus::Missing;
    const auto* record = mIngressConnections.findExact(expected);
    if (!record || record->loginState != LatestLoginState::Closing)
        return IngressIdentityStatus::Missing;
    return mIngressConnections.findIdentity(expected.connection_identity).status;
}

void MagicStar::DisconnectP2168Peer(P2168DisconnectRequest request) noexcept {
    // Hold the native peer only for this attempt. A pending close must let
    // native teardown release the old generation while identity is ambiguous.
    if (!request.source) return;
    auto peer = request.peer.lock();
    if (!peer) return;
    IngressSelection<BatchedNetworkPeer> expected{
        request.protocol, request.sequence, std::move(peer), std::move(request.identity)};

    const auto check = [&] {
        std::scoped_lock lock(mIngressMutex);
        return CheckP2168DisconnectLocked(expected);
    };
    const auto needsRetry = [&] {
        if (const auto status = check(); status != IngressIdentityStatus::Unique)
            return status == IngressIdentityStatus::Collision;
        if (native::sessionIdentity(*request.source) != expected.connection_identity) return false;
        auto network = ll::service::getNetworkSystem();
        if (!network) return true;

        bool matchesNativePeer = false;
        {
            std::scoped_lock lock(*network->mConnectionsMutex);
            if (auto connection = network->getConnectionFromId(*request.source)) {
                matchesNativePeer = SameIngressPeer(connection->mBatchedPeer.lock(), expected.peer);
            }
        }
        if (const auto status = check(); status != IngressIdentityStatus::Unique)
            return status == IngressIdentityStatus::Collision;
        if (!matchesNativePeer) return false;

#if MAGICSTAR_MANAGED_RAKNET_LAB
        switch (lab::interceptDisconnect(*network, *request.source, expected.peer)) {
        case lab::Disconnect::Handled: return false;
        case lab::Disconnect::Retry: return true;
        case lab::Disconnect::Stock: break;
        }
#endif

        if (request.route == P2168DisconnectRoute::Player) {
            if (auto handler = ll::service::getServerNetworkHandler()) {
                handler->disconnectClient(*request.source, SubClientId::PrimaryClient,
                                          Connection::DisconnectFailReason::BadPacket);
                return false;
            }
        }
        if (const auto& connector = network->mRemoteConnector) {
            connector->closeNetworkConnection(*request.source);
            return false;
        }
        return true;
    };

    try {
        if (!needsRetry()) return;
    } catch (...) {}
    try {
        std::scoped_lock lock(mIngressMutex);
        if (CheckP2168DisconnectLocked(expected) == IngressIdentityStatus::Missing) return;
        request.identity = std::move(expected.connection_identity);
        mP2168Disconnects.push_back(std::move(request));
    } catch (...) {}
}

void MagicStar::RejectLatestIngressSelection(
    LatestConnectionSelection const& expected) noexcept {
  try {
    std::scoped_lock lock(mIngressMutex);
    if (auto* record = mIngressConnections.findExact(expected)) {
      MarkLatestClosing(*record, expected);
    }
  } catch (...) {}
}

void MagicStar::FinishNativeClose(IngressSelection<BatchedNetworkPeer> const& expected) noexcept {
  try {
    IngressGenerationRemoval removed;
    {
      std::scoped_lock lock(mIngressMutex);
      removed = mIngressConnections.eraseExact(expected);
      if (removed == IngressGenerationRemoval::LastIdentityBinding)
        RetireIngressIdentityLocked(expected.connection_identity);
    }
    if (removed != IngressGenerationRemoval::Unmatched)
      getSelf().getLogger().info("MagicStar ingress status=close sequence={}", expected.sequence);
  } catch (...) {}
}
#endif

} // namespace magicstar
