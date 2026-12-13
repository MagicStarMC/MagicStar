#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "MagicStar/Native/NetworkIdentity.h"

#include "ll/api/mod/NativeMod.h"
#include "mc/network/connection/DisconnectFailReason.h"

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
    const auto closing = plugin.BeginNativeClose(source, callback);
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
    NetworkIdentifier const& source, CallbackGate::Lease const& callback
) noexcept {
    IngressSelection<BatchedNetworkPeer> closing;
    if (!callback && !isStopping()) return closing;
    try {
        auto identity = native::sessionIdentity(source);
        IngressLedger::RemovedSequences removed;
        {
            std::scoped_lock lock(mIngressMutex);
            if (isStopping()) PurgeExpiredIngressLocked();
            const auto found = mIngressConnections.findIdentity(identity);
            if (found.status == IngressIdentityStatus::Collision) return closing;
            auto* record = found.record;
            if (record && record->reverse.phase != P2168BackendPhase::Native) {
                if (auto peer = IngressLedger::retain(found.address, *record)) {
                    closing = {record->protocol, record->sequence, std::move(peer), std::move(identity)};
                    record->reverse.phase = P2168BackendPhase::Closing;
                    (void)mSessions.markClosing(record->identity.ownerKey, record->identity.connectionToken);
                    return closing;
                }
            }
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
