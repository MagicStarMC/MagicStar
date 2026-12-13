#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkIdentity.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/Bedrock.h"
#include "mc/network/BatchedNetworkPeer.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/NetworkIdentifier.h"
#include "mc/network/NetworkSystem.h"

#    include "MagicStar/Native/IsolatedCanary.h"
#    include "MagicStar/Native/P2168BackendBusiness.h"

#include <utility>

namespace magicstar {

bool MagicStar::IsRequestAdmissionCurrentLocked(std::uint64_t admission) const {
    return admission == mRequestAdmissionEpoch &&
           mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Active;
}

std::optional<SessionInsertResult> MagicStar::BeginRequestSession(
    const SessionIdentity& identity, int protocol, std::uint64_t admission) {
    std::scoped_lock lock(mIngressMutex);
    if (!IsRequestAdmissionCurrentLocked(admission)) return std::nullopt;
    PurgeExpiredIngressLocked();
    return mSessions.begin(identity.ownerKey, protocol, identity.connectionToken);
}

namespace {
constexpr int kP2168ProbeClientProtocol = 2225;

} // namespace

RequestDisposition MagicStar::ArmP2168BackendSettings(
    NetworkIdentifier const& source, NativeBootstrapHeader header,
    std::shared_ptr<BatchedNetworkPeer> const& peer, std::uint64_t admission,
    IngressSelection<BatchedNetworkPeer>& captured) {
    if (header.clientNetworkVersion != kP2168ProbeClientProtocol ||
        header.senderSubId != SubClientId::PrimaryClient || source.mType != NetworkIdentifier::Type::RakNet) {
        return RequestDisposition::PassOriginal;
    }
    const auto identity = native::sessionIdentity(source);
    std::scoped_lock lock(mIngressMutex);
    const bool bootstrap = static_cast<bool>(mP2168TargetDefinitions);
    if (!bootstrap) return RequestDisposition::PassOriginal;
    if (!peer || !IsRequestAdmissionCurrentLocked(admission)) return RequestDisposition::Drop;
    const auto found = mIngressConnections.findIdentity(identity);
    if (!found.record || found.record->protocol != kP2168ProbeClientProtocol ||
        found.record->reverse.phase != P2168BackendPhase::Native ||
        !SameIngressPeer(IngressLedger::retain(found.address, *found.record), peer)) return RequestDisposition::Drop;
    captured = {kP2168ProbeClientProtocol, found.record->sequence, peer, identity};
    {
        auto publication = std::make_shared<packet_adapters::P2168BackendBusinessPublication>();
        if (mSessions.begin(identity.ownerKey, captured.protocol, identity.connectionToken) != SessionInsertResult::Inserted)
            return RequestDisposition::Drop;
        found.record->reverse.publication = std::move(publication);
    }
    found.record->reverse.phase = P2168BackendPhase::AwaitingLogin;
    return RequestDisposition::ForwardP2168Settings;
}

bool MagicStar::IsP2168SettingsProbeCurrent(
    NetworkIdentifier const& source, IngressSelection<BatchedNetworkPeer> const& captured) noexcept {
    try {
        const auto network = ll::service::getNetworkSystem();
        if (!network || !captured.peer) return false;
        {
            std::scoped_lock lock(*network->mConnectionsMutex);
            const auto* connection = network->getConnectionFromId(source);
            if (!connection || !SameIngressPeer(connection->mBatchedPeer.lock(), captured.peer)) return false;
        }
        std::scoped_lock lock(mIngressMutex);
        const auto* record = mIngressConnections.findUnique(captured);
        return record && (record->reverse.phase == P2168BackendPhase::SettingsOnly ||
                          record->reverse.phase == P2168BackendPhase::AwaitingLogin) &&
               mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Active;
    } catch (...) {
        return false;
    }
}

RequestDisposition MagicStar::processRequest(
    NetworkIdentifier const& source, NativeBootstrapHeader header
    , IngressSelection<BatchedNetworkPeer>& captured
) {
  captured = {};
  const auto admission = [&]() -> std::optional<std::uint64_t> {
    std::scoped_lock lock(mIngressMutex);
    if (mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active)
      return std::nullopt;
    return mRequestAdmissionEpoch;
  }();
  if (!admission) return RequestDisposition::PassOriginal;
  const int protocol = header.clientNetworkVersion;
  auto& logger = getSelf().getLogger();
  if (source.mType == NetworkIdentifier::Type::Invalid ||
      (source.mType == NetworkIdentifier::Type::NetherNet &&
       !source.mNetherNetId.isValid())) {
    logger.warn("MagicStar dropped unassigned network identity (protocol={})",
                protocol);
    return RequestDisposition::Drop;
  }

  try {
    // The decoded network-settings source identifies a real native connection.
    // Bind before Login arrives; do not intercept WebKey ownership to observe
    // acceptance.
    if (auto network = ll::service::getNetworkSystem()) {
      if (auto connection = network->getConnectionFromId(source)) {
        if (auto peer = connection->mBatchedPeer.lock()) {
          bindIngress(source, peer, protocol, *admission);
          const auto reverse = ArmP2168BackendSettings(source, header, peer, *admission, captured);
          if (reverse != RequestDisposition::PassOriginal) return reverse;
        }
      }
    }
  } catch (...) {
  }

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

} // namespace magicstar
