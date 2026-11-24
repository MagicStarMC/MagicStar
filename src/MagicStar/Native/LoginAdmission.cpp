#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkIdentity.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/Bedrock.h"
#include "mc/network/BatchedNetworkPeer.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/NetworkIdentifier.h"
#include "mc/network/NetworkSystem.h"
#include "mc/network/packet/RequestNetworkSettingsPacket.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "mc/network/packet/LoginPacket.h"
#endif

#include <utility>

namespace magicstar {

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
namespace {
constexpr int kP1001Protocol = 1001;
}
#endif

bool MagicStar::IsRequestAdmissionCurrentLocked(std::uint64_t admission) const {
    return admission == mRequestAdmissionEpoch &&
           mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Active;
}

std::optional<SessionInsertResult> MagicStar::BeginRequestSession(
    const SessionIdentity& identity, int protocol, std::uint64_t admission) {
    std::scoped_lock lock(mIngressMutex);
    if (!IsRequestAdmissionCurrentLocked(admission)) return std::nullopt;
    return mSessions.begin(identity.ownerKey, protocol, identity.connectionToken);
}

RequestDisposition MagicStar::processRequest(
    NetworkIdentifier const& source, RequestNetworkSettingsPacket const& packet
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    ,
    LatestConnectionSelection& captured
#endif
) {
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
  captured = {};
#endif
  const auto admission = [&]() -> std::optional<std::uint64_t> {
    std::scoped_lock lock(mIngressMutex);
    if (mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active)
      return std::nullopt;
    return mRequestAdmissionEpoch;
  }();
  if (!admission) return RequestDisposition::PassOriginal;
  int protocol = packet.mClientNetworkVersion;
  auto& logger = getSelf().getLogger();
  if (source.mType == NetworkIdentifier::Type::Invalid ||
      (source.mType == NetworkIdentifier::Type::NetherNet &&
       !source.mNetherNetId.isValid())) {
    logger.warn("MagicStar dropped unassigned network identity (protocol={})",
                protocol);
    return RequestDisposition::Drop;
  }

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
  if (mLoginCanaryReady.load(std::memory_order_acquire) &&
      mStartGameAdapterReady.load(std::memory_order_acquire) &&
      !mOutboundSnapshotVerified.load(std::memory_order_acquire)) {
    verifyOutboundSnapshot(source);
  }
#endif

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
  std::shared_ptr<BatchedNetworkPeer> latestPeer;
#endif
  try {
    // The decoded network-settings source identifies a real native connection.
    // Bind before Login arrives; do not intercept WebKey ownership to observe
    // acceptance.
    if (auto network = ll::service::getNetworkSystem()) {
      if (auto connection = network->getConnectionFromId(source)) {
        if (auto peer = connection->mBatchedPeer.lock()) {
          bindIngress(source, peer, protocol, *admission);
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
          latestPeer = std::move(peer);
#endif
        }
      }
    }
  } catch (...) {
  }

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
  if (IsLatestLoginProtocolReady(protocol)) {
    if (protocol == 2193 && packet.mSenderSubId != SubClientId::PrimaryClient) {
      return RequestDisposition::NativeVersionReject;
    }
    try {
      auto identity = native::sessionIdentity(source);
      if (armLatestLogin(identity, latestPeer, protocol, *admission, captured)) {
        logger.info(
            "MagicStar latest_login stage=request_forward protocol={} "
            "native_protocol={}",
            protocol, ProtocolRegistry::kCanonicalProtocol);
        return RequestDisposition::ForwardCanonicalCanary;
      }
    } catch (...) {
    }
    RejectLatestIngressSelection(captured);
    logger.warn("MagicStar latest_login stage=request_rejected protocol={}",
                protocol);
    return RequestDisposition::NativeVersionReject;
  }
#endif

  auto descriptor = mRegistry.find(protocol);
  if (!descriptor.has_value()) {
    logger.warn("MagicStar rejected unknown protocol={}", protocol);
    // Let the native handler emit its tested VersionMismatch response. Calling
    // disconnectClient from this pre-login boundary is unsafe on the target
    // BDS.
    return RequestDisposition::PassOriginal;
  }

  logger.info("MagicStar captured protocol={} game_version={} enabled={}",
              descriptor->id, descriptor->gameVersion, descriptor->enabled);

  if (!descriptor->enabled) {
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    if (protocol == kP1001Protocol &&
        mLoginCanaryReady.load(std::memory_order_acquire)) {
      auto identity = native::sessionIdentity(source);
      auto result = BeginRequestSession(identity, protocol, *admission);
      if (!result) return RequestDisposition::PassOriginal;
      if (result == SessionInsertResult::Inserted) {
        if (!mInboundBoundaryObserved.load(std::memory_order_relaxed)) {
          std::scoped_lock lock(mIngressMutex);
          if (IsRequestAdmissionCurrentLocked(*admission)) {
            (void)mSessions.erase(identity.ownerKey, identity.connectionToken);
          }
          return RequestDisposition::NativeVersionReject;
        }
        if (!bindNegotiatedProtocol(identity, protocol, *admission)) {
          return RequestDisposition::NativeVersionReject;
        }
        logger.info(
            "MagicStar p1001 login canary stage=request_forward protocol={}",
            protocol);
        return RequestDisposition::ForwardCanonicalCanary;
      }
      logger.warn(
          "MagicStar p1001 login canary stage=request_reject protocol={}",
          protocol);
      return RequestDisposition::NativeVersionReject;
    }
#endif
    // The native handler owns the pre-login version-mismatch teardown.
    return RequestDisposition::PassOriginal;
  }

  auto identity = native::sessionIdentity(source);
  auto result = BeginRequestSession(identity, protocol, *admission);
  if (!result) return RequestDisposition::PassOriginal;
  if (result == SessionInsertResult::Duplicate) {
    logger.warn(
        "MagicStar rejected duplicate active network identity (protocol={})",
        protocol);
    return RequestDisposition::NativeVersionReject;
  }
  if (result == SessionInsertResult::CapacityExceeded) {
    logger.warn(
        "MagicStar rejected protocol={} because pending session capacity is "
        "full",
        protocol);
    return RequestDisposition::NativeVersionReject;
  }

  // The enabled protocol is already the BDS canonical protocol. No packet or
  // Ping mutation is needed in F001; the original handler continues with native
  // online auth.
  return RequestDisposition::PassOriginal;
}

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
bool MagicStar::armLatestLogin(SessionIdentity const& identity,
                               std::shared_ptr<BatchedNetworkPeer> const& peer,
                               int expected_protocol, std::uint64_t admission,
                               LatestConnectionSelection& captured) {
  captured = {};
  std::scoped_lock lock(mIngressMutex);
  if (!peer || !IsRequestAdmissionCurrentLocked(admission)) return false;
  mIngressConnections.purgeExpired();
  auto* bound = mIngressConnections.findPeer(peer.get());
  if (!bound || !SameIngressPeer(IngressLedger::retain(peer.get(), *bound), peer) ||
      bound->identity != identity || bound->protocol != expected_protocol) return false;
  auto& record = *bound;
  captured.protocol = record.protocol;
  captured.sequence = record.sequence;
  captured.peer = peer;
  captured.connection_identity = record.identity;
  captured.disposition = LatestStartGameDisposition::Reject;
  if (record.loginState != LatestLoginState::None ||
      !IsLatestLoginProtocolReady(expected_protocol)) {
    return false;
  }
  if (mIngressConnections.findIdentity(identity).status == IngressIdentityStatus::Collision)
    return false;
  // SessionMap takes its own lock; no caller takes these locks in reverse
  // order.
  if (mSessions.begin(identity.ownerKey, expected_protocol,
                      identity.connectionToken) !=
      SessionInsertResult::Inserted) {
    return false;
  }
  record.loginState = LatestLoginState::AwaitingLogin;
  captured.disposition = LatestStartGameDisposition::Negotiating;
  return true;
}

bool MagicStar::processLatestLogin(
    NetworkIdentifier const& source, std::shared_ptr<LoginPacket> const& packet,
    LatestConnectionSelection& captured) noexcept {
  captured = {};
  try {
    auto identity = native::sessionIdentity(source);
    {
      std::scoped_lock lock(mIngressMutex);
      const auto found = mIngressConnections.findIdentity(identity);
      if (found.status == IngressIdentityStatus::Collision) return false;
      const auto* match = found.record;
      if (!match || !OwnsLatestIngress(match->protocol, match->loginState)) return true;
      auto retained = IngressLedger::retain(found.address, *match);
      if (!retained) return false;
      captured.protocol = match->protocol;
      captured.sequence = match->sequence;
      captured.peer = std::move(retained);
      captured.connection_identity = match->identity;
      captured.disposition = LatestStartGameDisposition::Reject;
    }
    if (!IsLatestLoginCurrent(captured, LatestLoginState::Prepared)) {
      RejectLatestIngressSelection(captured);
      return false;
    }
    std::shared_ptr<BatchedNetworkPeer> currentPeer;
    if (auto network = ll::service::getNetworkSystem()) {
      if (auto connection = network->getConnectionFromId(source)) {
        currentPeer = connection->mBatchedPeer.lock();
      }
    }
    bool accepted = false;
    {
      std::scoped_lock lock(mIngressMutex);
      auto* record = mIngressConnections.findUnique(captured);
      if (record && currentPeer && SameIngressPeer(currentPeer, captured.peer) &&
          record->loginState == LatestLoginState::Prepared &&
          mHookLifecycle.load(std::memory_order_acquire) ==
              NativeHookLifecycle::Active &&
          IsLatestLoginProtocolReady(captured.protocol) && packet &&
          (captured.protocol != 2193 || packet->mSenderSubId == SubClientId::PrimaryClient) &&
          packet->mClientNetworkVersion == ProtocolRegistry::kCanonicalProtocol &&
          mSessions.markLoginForwarded(
              identity.ownerKey, identity.connectionToken, captured.protocol)) {
        record->loginState = LatestLoginState::Forwarded;
        captured.disposition = captured.protocol == 2193
                                   ? LatestStartGameDisposition::Joining
                                   : LatestStartGameDisposition::Convert;
        accepted = true;
      }
    }
    if (!accepted) {
      RejectLatestIngressSelection(captured);
    }
    getSelf().getLogger().info(
        "MagicStar latest_login stage={} sequence={} protocol={} "
        "native_protocol={}",
        accepted ? "native_forward" : "native_rejected", captured.sequence,
        captured.protocol, ProtocolRegistry::kCanonicalProtocol);
    return accepted;
  } catch (...) {
    RejectLatestIngressSelection(captured);
    return false;
  }
}
#endif

} // namespace magicstar
