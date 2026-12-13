#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/Native/P1001BackendTransport.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/Bedrock.h"
#include "mc/network/BatchedNetworkPeer.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/NetworkIdentifier.h"
#include "mc/network/NetworkSystem.h"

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

RequestDisposition MagicStar::processRequest(
    NetworkIdentifier const& source, NativeBootstrapHeader header, std::shared_ptr<BatchedNetworkPeer>& admittedPeer
) {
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
          if (protocol == packet_adapters::p1001_backend::kClientProtocol &&
              header.senderSubId == SubClientId::PrimaryClient && source.mType == NetworkIdentifier::Type::RakNet) {
            const auto identity = native::sessionIdentity(source);
            std::scoped_lock lock(mIngressMutex);
            if (!IsRequestAdmissionCurrentLocked(*admission) || !mP1001World) return RequestDisposition::Drop;
            const auto match = mIngressConnections.findIdentity(identity);
            if (!match.record || match.record->protocol != protocol || match.record->p1001_backend ||
                !SameIngressPeer(IngressLedger::retain(match.address, *match.record), peer))
              return RequestDisposition::Drop;
            auto owner = std::make_shared<native::P1001OwnedBackend>(match.record->sequence, mP1001World);
            if (mSessions.begin(identity.ownerKey, protocol, identity.connectionToken) != SessionInsertResult::Inserted)
              return RequestDisposition::Drop;
            match.record->p1001_backend = std::move(owner);
            admittedPeer = peer;
            return RequestDisposition::ForwardP1001Settings;
          }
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
