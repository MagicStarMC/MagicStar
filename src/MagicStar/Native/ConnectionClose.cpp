#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "MagicStar/Native/NetworkIdentity.h"

#include "ll/api/mod/NativeMod.h"
#include "mc/network/connection/DisconnectFailReason.h"

#include <utility>

namespace magicstar {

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
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    const auto closing = plugin.BeginNativeClose(source, callback);
    struct FinishClose {
        MagicStar& plugin;
        IngressSelection<BatchedNetworkPeer> const& selection;
        ~FinishClose() { if (selection.peer) plugin.FinishNativeClose(selection); }
    } finish{plugin, closing};
#else
    (void)plugin.BeginNativeClose(source, callback);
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
    NetworkIdentifier const& source, CallbackGate::Lease const& callback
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
        {
            std::scoped_lock lock(mIngressMutex);
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
            if (isStopping()) mIngressConnections.purgeExpired();
            const auto found = mIngressConnections.findIdentity(identity);
            if (found.status == IngressIdentityStatus::Collision) return closing;
            auto* record = found.record;
            if (record && (record->protocol == 1001 ||
                           OwnsLatestIngress(record->protocol, record->loginState))) {
                auto peer = IngressLedger::retain(found.address, *record);
                if (!peer) return closing;
                closing = {record->protocol, record->sequence, std::move(peer), std::move(identity)};

                // Native teardown may emit its last controls before it returns.
                record->loginState = LatestLoginState::Closing;
                record->p2168_recipes.close();
                record->p2193_recipes.close();
                (void)mSessions.markClosing(record->identity.ownerKey, record->identity.connectionToken);
                return closing;
            }
            if (!callback) return closing;
#endif

            // Admission shares this lock. A replacement can register after
            // all metadata for the passive connection has been retired.
            removed = mIngressConnections.eraseIdentity(identity);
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
        for (std::size_t index = 0; index < removed.count; ++index) {
            getSelf().getLogger().info("MagicStar ingress status=close sequence={}", removed.values[index]);
        }
    } catch (...) {
        // Local bookkeeping must leave the native disconnect callable.
    }
    return closing;
}

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
void MagicStar::FinishNativeClose(IngressSelection<BatchedNetworkPeer> const& expected) noexcept {
  try {
    IngressGenerationRemoval removed;
    {
      std::scoped_lock lock(mIngressMutex);
      removed = mIngressConnections.eraseExact(expected);
      if (removed == IngressGenerationRemoval::LastIdentityBinding) {
        auto const& identity = expected.connection_identity;
        mLatestMovementProbe.erase(identity.ownerKey, identity.connectionToken);
        (void)mSessions.erase(identity.ownerKey, identity.connectionToken);
      }
    }
    if (removed != IngressGenerationRemoval::Unmatched)
      getSelf().getLogger().info("MagicStar ingress status=close sequence={}", expected.sequence);
  } catch (...) {}
}
#endif

} // namespace magicstar
