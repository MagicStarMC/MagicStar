#include "MagicStar/MagicStar.h"
#if MAGICSTAR_MANAGED_RAKNET_LAB
#include "MagicStar/Native/ManagedRakLab.h"
#endif

#include "MagicStar/Native/OfflineAccounts.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/Runtime/MixedNativeLane.h"
#include "ll/api/mod/ModManagerRegistry.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/Bedrock.h"
#include "mc/certificates/identity/PlayerAuthenticationType.h"
#include "mc/network/ConnectionRequest.h"
#include "mc/network/BatchedNetworkPeer.h"
#include "mc/network/CompressedNetworkPeer.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/NetworkIdentifier.h"
#include "mc/network/NetworkSystem.h"
#include "mc/network/packet/LoginPacket.h"

#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <utility>

namespace magicstar {

namespace {

#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
constexpr bool kMixedNativeLanes = true;
#else
constexpr bool kMixedNativeLanes = false;
#endif

[[nodiscard]] constexpr MixedNativeLane ObserveNativeLane(NetworkIdentifier::Type transport) noexcept {
    switch (transport) {
    case NetworkIdentifier::Type::RakNet: return MixedNativeLane::RakNet;
    case NetworkIdentifier::Type::NetherNet: return MixedNativeLane::NetherNet;
    default: return MixedNativeLane::Other;
    }
}

[[nodiscard]] std::shared_ptr<BatchedNetworkPeer> RetainNativeBootstrapPeer(
    NetworkSystem& network, NetworkIdentifier const& source, int protocol) {
    (void)protocol;
    // Native owns the raw table entry. Retain only its shared peer while the
    // connection table is locked, then release the lock before admission.
    std::scoped_lock lock(*network.mConnectionsMutex);
    const auto* connection = network.getConnectionFromId(source);
    return connection ? connection->mBatchedPeer.lock() : nullptr;
}

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
// The first login that needs it resolves the plugin data directory once.
native::OfflineAccounts& offlineAccounts() {
    static native::OfflineAccounts store{
        MagicStar::getInstance().getSelf().getDataDir() / "offline-accounts.tsv"};
    return store;
}
#endif

} // namespace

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
    PurgeExpiredIngressLocked();
    return mSessions.begin(identity.ownerKey, protocol, identity.connectionToken);
}

RequestDisposition MagicStar::processRequest(
    NetworkIdentifier const& source, NativeBootstrapHeader header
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
  const int protocol = header.clientNetworkVersion;
  auto& logger = getSelf().getLogger();
  if (source.mType == NetworkIdentifier::Type::Invalid ||
      (source.mType == NetworkIdentifier::Type::NetherNet &&
       !source.mNetherNetId.isValid())) {
    logger.warn("MagicStar dropped unassigned network identity (protocol={})",
                protocol);
    return RequestDisposition::Drop;
  }

  // A mismatched route cannot even become a passive witness in the ledger.
#if MAGICSTAR_MANAGED_RAKNET_LAB && !defined(MAGICSTAR_SHARED_WORLD)
  if (P120ReadinessBit(protocol) && !lab::hasActiveListener())
    return RequestDisposition::NativeVersionReject;
#endif
  if (!AllowsMixedNativeLane(kMixedNativeLanes, protocol, ObserveNativeLane(source.mType),
                              header.senderSubId == SubClientId::PrimaryClient)) {
    return RequestDisposition::NativeVersionReject;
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
      if (auto peer = RetainNativeBootstrapPeer(*network, source, protocol)) {
#if defined(MAGICSTAR_SHARED_WORLD)
        if (UsesFixedCompression(protocol) && IsLatestLoginProtocolReady(protocol)) {
          std::scoped_lock lock(*network->mConnectionsMutex);
          auto* connection = network->getConnectionFromId(source);
          if (!connection || !SameIngressPeer(peer, connection->mBatchedPeer.lock()))
            return RequestDisposition::Drop;
          auto codec = connection->mCompressedPeer.lock();
          if (!codec || codec->mCompressionEnabled) return RequestDisposition::Drop;
          codec->mHybridCompressionEnabled = false;
        }
#endif
        bindIngress(source, peer, protocol, *admission);
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        latestPeer = std::move(peer);
#endif
      }
    }
  } catch (...) {
  }

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
  if (IsLatestLoginProtocolReady(protocol)) {
    if ((protocol == 2259 || protocol == 2193 || protocol == 975 || UsesP944ItemBinding(protocol)) && header.senderSubId != SubClientId::PrimaryClient) {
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
  PurgeExpiredIngressLocked();
  auto* bound = mIngressConnections.findPeer(peer.get());
  if (!bound || !SameIngressPeer(IngressLedger::retain(peer.get(), *bound), peer) ||
      bound->identity != identity || bound->protocol != expected_protocol) return false;
  if constexpr (kMixedNativeLanes) {
    const auto* route = FindMixedNativeRoute(expected_protocol);
    if (route && !route->accepts(ObserveNativeLane(bound->transport))) return false;
  }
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

void MagicStar::bindDecodedLogin(LatestConnectionSelection const& selected, Packet const& packet) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = mIngressConnections.findUnique(selected);
  if (!record || record->loginState != LatestLoginState::Prepared) return;
  if (record->protocol == 2259 || record->offlineLogin) record->decodedLogin = &packet;
  else if (record->verifiedLogin) record->verifiedLogin->decoded = &packet;
}

std::optional<native::LegacyIdentity> MagicStar::takeVerifiedLogin(
    NetworkIdentifier const& source, Packet const& packet) {
  const auto identity = native::sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto found = mIngressConnections.findIdentity(identity);
  if (found.status != IngressIdentityStatus::Unique || !found.record) return std::nullopt;
  auto& record = *found.record;
  if (record.loginState != LatestLoginState::Forwarded || !record.verifiedLogin ||
      record.verifiedLogin->decoded != &packet ||
      mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active) return std::nullopt;
  auto verified = std::move(record.verifiedLogin);
  return verified->identity;
}

std::optional<native::LegacyIdentity> MagicStar::takeOfflineLogin(
    NetworkIdentifier const& source, Packet const& packet) {
  const auto identity = native::sessionIdentity(source);
  IngressSelection<BatchedNetworkPeer> captured;
  std::shared_ptr<native::OfflineLogin> proof;
  {
    std::scoped_lock lock(mIngressMutex);
    const auto found = mIngressConnections.findIdentity(identity);
    const auto* record = found.record;
    if (!record || record->loginState != LatestLoginState::Forwarded ||
        record->decodedLogin != &packet || !record->offlineLogin ||
        (record->protocol != 2259 && !mLegacySelfSigned.load(std::memory_order_acquire)) ||
        mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active) return std::nullopt;
    captured = {record->protocol, record->sequence, IngressLedger::retain(found.address, *record), identity};
    if (!captured.peer) return std::nullopt;
    proof = record->offlineLogin;
  }
  // The native request accessor may re-enter BDS. Revalidate the exact
  // generation and proof after the call, without holding the ingress lock.
  const auto* request = static_cast<LoginPacket const&>(packet).mConnectionRequest.get();
  if (!request || static_cast<int>(request->mAuthenticationType) != static_cast<int>(PlayerAuthenticationType::SelfSigned) ||
      native::normalizeOfflineId(request->getSelfSignedId()) != native::normalizeOfflineId(proof->selfSignedId))
    return std::nullopt;
  {
    std::scoped_lock lock(mIngressMutex);
    if (mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active) return std::nullopt;
    proof = native::consumeOfflineProof(mIngressConnections, captured, proof, &packet);
    if (!proof) return std::nullopt;
  }

  auto& logger = getSelf().getLogger();
  auto local = proof->identity;
  bool reused = false;
  // Auth selects the account by the final UUID. Never preselect someone
  // else's password-protected profile, including while Auth is disabled.
  try {
    if (!ll::mod::ModManagerRegistry::getInstance().hasMod("MagicStarAuth") &&
        !std::filesystem::exists(getSelf().getModDir().parent_path() / "MagicStarAuth" / "manifest.json")) {
      const auto selected = offlineAccounts().shareOfflineName(local.name, {local.xuid, local.uuid});
      if (!selected) {
        logger.warn("MagicStar offline_login stage=name_table_unavailable identity=original");
      } else if (selected->xuid != local.xuid || selected->uuid != local.uuid) {
        // Only the local account identifiers change. The current key and signed request stay intact.
        std::memcpy(local.xuid, selected->xuid.c_str(), selected->xuid.size() + 1);
        std::memcpy(local.uuid, selected->uuid.c_str(), selected->uuid.size() + 1);
        reused = true;
      }
    }
  } catch (...) {
    logger.warn("MagicStar offline_login stage=name_table_unavailable identity=original");
  }

  // A nickname match is not evidence for a Full login. Do not register the
  // alias or create a second migration record on each new SelfSignedId.
  if (captured.protocol == 2259 && !reused) {
    using Status = native::RememberStatus;
    auto status = Status::Unavailable;
    try {
      status = offlineAccounts().remember(proof->selfSignedId, local.xuid, local.uuid);
    } catch (...) {}
    if (status != Status::Recorded && status != Status::Unchanged) {
      logger.warn("MagicStar offline_login stage=record_failed reason={} migration=unavailable",
                  status == Status::Conflict ? "conflict" : status == Status::WriteFailed ? "write" : "read_or_format");
    }
  }

  // Keep only this generation's final local identity, after any name-based
  // restoration. The signed login proof stays consumed and is never reused.
  {
    std::scoped_lock lock(mIngressMutex);
    auto* active = mIngressConnections.findUnique(captured);
    if (!active || active->loginState != LatestLoginState::Forwarded || active->decodedLogin != &packet ||
        mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active)
      return std::nullopt;
    active->offlineChat = IngressRecord::ChatIdentity{local.name, local.xuid};
  }
  if (reused) logger.info("MagicStar offline_login stage=name_restored protocol={}", captured.protocol);
  logger.info("MagicStar offline_login stage=admitted status=1 protocol={}", captured.protocol);
  return local;
}

native::OfficialProfile MagicStar::resolveOfficialLogin(
    NetworkIdentifier const& source, Packet const& packet, std::string const& xuid) {
  const auto* request = static_cast<LoginPacket const&>(packet).mConnectionRequest.get();
  if (!request || static_cast<int>(request->mAuthenticationType) != static_cast<int>(PlayerAuthenticationType::Full))
    return {native::ProfileStatus::Native};
  std::string self;
  try { self = request->getSelfSignedId(); } catch (...) {} // A known XUID can restore without a client ID.
  const auto identity = native::sessionIdentity(source);
  int forwardedProtocol = 0;
  {
    std::scoped_lock lock(mIngressMutex);
    if (mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active)
      return {native::ProfileStatus::Native};
    const auto found = mIngressConnections.findIdentity(identity);
    const auto* record = found.record;
    if (record && record->protocol == 2259 && record->loginState == LatestLoginState::Forwarded &&
        record->decodedLogin == &packet && IngressLedger::retain(found.address, *record))
      forwardedProtocol = record->protocol;
  }
  return offlineAccounts().resolveOfficial(forwardedProtocol, static_cast<int>(request->mAuthenticationType), self, xuid);
}

bool MagicStar::processLatestLogin(
    NetworkIdentifier const& source, std::optional<NativeBootstrapHeader> header,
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
      currentPeer = RetainNativeBootstrapPeer(*network, source, captured.protocol);
    }
#if defined(MAGICSTAR_SHARED_WORLD)
    auto world = prepareSharedWorld(captured.protocol);
#endif
    bool accepted = false;
    {
      std::scoped_lock lock(mIngressMutex);
      auto* record = mIngressConnections.findUnique(captured);
      if (record && currentPeer && SameIngressPeer(currentPeer, captured.peer) &&
          record->loginState == LatestLoginState::Prepared &&
          mHookLifecycle.load(std::memory_order_acquire) ==
              NativeHookLifecycle::Active &&
          IsLatestLoginProtocolReady(captured.protocol) && header &&
          AllowsMixedNativeLane(kMixedNativeLanes, captured.protocol, ObserveNativeLane(source.mType),
                                header->senderSubId == SubClientId::PrimaryClient) &&
          ((captured.protocol != 2259 && captured.protocol != 2193 && captured.protocol != 975 && !UsesP944ItemBinding(captured.protocol)) ||
           header->senderSubId == SubClientId::PrimaryClient) &&
          header->clientNetworkVersion == ProtocolRegistry::kCanonicalProtocol &&
          mSessions.markLoginForwarded(
              identity.ownerKey, identity.connectionToken, captured.protocol)) {
        record->loginState = LatestLoginState::Forwarded;
#if defined(MAGICSTAR_SHARED_WORLD)
        record->sharedWorld = std::move(world);
#endif
        captured.disposition = captured.protocol == 2193
                                   ? LatestStartGameDisposition::Joining
                                   : LatestStartGameDisposition::Convert;
        accepted = true;
      }
    }
    if (!accepted) {
      RejectLatestIngressSelection(captured);
    }
    return accepted;
  } catch (...) {
    RejectLatestIngressSelection(captured);
    return false;
  }
}
#endif

} // namespace magicstar
