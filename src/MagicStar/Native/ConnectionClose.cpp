#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "MagicStar/Native/NetworkIdentity.h"

#include "ll/api/mod/NativeMod.h"
#include "mc/network/connection/DisconnectFailReason.h"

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
    LatestConnectionSelection closing;
    try {
        if (callback || plugin.isStopping()) closing = plugin.SelectLatestConnection(source);
    } catch (...) {
        closing.disposition = LatestStartGameDisposition::Reject;
    }
    const bool owned = static_cast<bool>(closing.peer);
    struct FinishClose {
        MagicStar& plugin;
        LatestConnectionSelection const* selection;
        ~FinishClose() { if (selection) plugin.FinishNativeClose(*selection); }
    } finish{plugin, owned ? &closing : nullptr};
    if (owned) {
        // Native teardown may emit its last controls before it returns.
        plugin.BeginNativeClose(closing);
    } else if (callback && closing.disposition != LatestStartGameDisposition::Reject) {
        plugin.onConnectionClosed(source);
    }
#else
    if (callback) plugin.onConnectionClosed(source);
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

void MagicStar::onConnectionClosed(NetworkIdentifier const& source) {
    auto identity = native::sessionIdentity(source);
    eraseIngress(identity);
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

void MagicStar::eraseIngress(SessionIdentity const& identity) noexcept {
    try {
        const auto removed = [&] {
            std::scoped_lock lock(mIngressMutex);
            return mIngressConnections.eraseIdentity(identity);
        }();
        for (std::size_t index = 0; index < removed.count; ++index) {
            getSelf().getLogger().info("MagicStar ingress status=close sequence={}", removed.values[index]);
        }
    } catch (...) {}
}

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
void MagicStar::BeginNativeClose(LatestConnectionSelection const& expected) noexcept {
  try {
    std::scoped_lock lock(mIngressMutex);
    if (auto* record = mIngressConnections.findExact(expected)) {
      record->loginState = LatestLoginState::Closing;
      record->p2168_recipes.close();
      record->p2193_recipes.close();
      (void)mSessions.markClosing(record->identity.ownerKey, record->identity.connectionToken);
    }
  } catch (...) {}
}

void MagicStar::FinishNativeClose(LatestConnectionSelection const& expected) noexcept {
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
