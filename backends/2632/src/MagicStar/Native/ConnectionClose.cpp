#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "MagicStar/Native/NetworkIdentity.h"

#include "ll/api/mod/NativeMod.h"
#include "mc/network/connection/DisconnectFailReason.h"

#    include "MagicStar/Native/P1001BackendTransport.h"

#include <utility>

namespace magicstar {

void MagicStar::RetireIngressIdentityLocked(SessionIdentity const& identity) {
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
    const auto closing = plugin.BeginNativeClose(network, source, callback);
    struct FinishClose {
        MagicStar& plugin;
        IngressSelection<BatchedNetworkPeer> const& selection;
        ~FinishClose() { if (selection.peer) plugin.FinishNativeClose(selection); }
    } finish{plugin, closing};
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
    [[maybe_unused]] NetworkSystem& network, NetworkIdentifier const& source, CallbackGate::Lease const& callback
) noexcept {
    IngressSelection<BatchedNetworkPeer> closing;
    if (!callback && !isStopping()) return closing;
    try {
        auto identity = native::sessionIdentity(source);
        const auto reverse = selectP1001Recipient(network, source);
        if (reverse.route == native::P1001Route::Retired) return closing;
        IngressLedger::RemovedSequences removed;
        {
            std::scoped_lock lock(mIngressMutex);
            if (reverse.route == native::P1001Route::Owned) {
                auto* record = mIngressConnections.findUnique(reverse.connection);
                if (!record || record->p1001_backend != reverse.owner) return closing;
                (void)reverse.owner->session.close(record->sequence);
                (void)mSessions.markClosing(record->identity.ownerKey, record->identity.connectionToken);
                return reverse.connection;
            }
            // Ownership can change while close waits for the ledger lock.
            if (!mIngressConnections.visitIdentity(identity, [](const auto*, const IngressRecord& record) {
                    return !record.p1001_backend;
                })) return closing;
            if (!callback) return closing;

            // Admission shares this lock. Retire the identity before sweeping
            // other peers or allowing a replacement to register.
            RetireIngressIdentityLocked(identity);
            removed = mIngressConnections.eraseIdentity(identity);
            PurgeExpiredIngressLocked();
        }
        for (std::size_t index = 0; index < removed.count; ++index) {
            getSelf().getLogger().info("MagicStar ingress status=close sequence={}", removed.values[index]);
        }
    } catch (...) {
        // Local bookkeeping must leave the native disconnect callable.
    }
    return closing;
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

} // namespace magicstar
