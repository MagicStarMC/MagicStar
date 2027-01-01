#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkHookEntrypoints.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "MagicStar/Native/DiagnosticEnvironment.h"
#    include "MagicStar/Runtime/MixedNativeLane.h"
#    include "MagicStar/Common/PacketCursor.h"
#    include "MagicStar/PacketAdapters/P120/P618ChunkDelivery.h"
#    include "MagicStar/PacketAdapters/P120/P622ChunkDelivery.h"
#    include "MagicStar/PacketAdapters/P120/P630ChunkDelivery.h"
#    include "MagicStar/PacketAdapters/P120/P649ChunkDelivery.h"
#    include "MagicStar/PacketAdapters/P120/P120OlderChat.h"
#    include "MagicStar/PacketAdapters/P120/P120Pre662Movement.h"
#    include "MagicStar/PacketAdapters/P120/P662ChunkDelivery.h"
#    include "MagicStar/PacketAdapters/P120/P662Movement.h"
#    include "MagicStar/PacketAdapters/P120/P671Chat.h"
#    include "MagicStar/PacketAdapters/P120/P671Movement.h"
#    include "MagicStar/PacketAdapters/P120/P671PostPackControl.h"
#    include "MagicStar/Native/P121WindowsLogin.h"
#    include "MagicStar/Native/P2259OnlineLogin.h"
#    include "MagicStar/Native/OfflineLogin.h"
#    include "MagicStar/Native/LegacyLoginProof.h"
#    include "MagicStar/PacketAdapters/Common/InventoryFeedbackObservation.h"
#    include "MagicStar/PacketAdapters/Common/LoginFrame.h"
#    include "MagicStar/PacketAdapters/P2225/P2225Disconnect.h"
#    include "MagicStar/PacketAdapters/P2168/P2168PlayerChat.h"
#    include "MagicStar/PacketAdapters/P2259/P2259Routes.h"
#    include "MagicStar/Native/LegacyPacketObservation.h"
#    include "ll/api/mod/NativeMod.h"
#endif

#include <atomic>
#include <utility>

namespace magicstar {

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
namespace {

std::string InventoryBodyHex(std::string_view body) {
  constexpr std::string_view digits = "0123456789abcdef";
  std::string hex;
  hex.reserve(body.size() * 2);
  for (const unsigned char byte : body) {
    hex.push_back(digits[byte >> 4]);
    hex.push_back(digits[byte & 15]);
  }
  return hex;
}

} // namespace

IngressSelection<BatchedNetworkPeer> MagicStar::CaptureNativeInventoryObservation(
    BatchedNetworkPeer const* peer) noexcept {
  try {
    std::scoped_lock lock(mIngressMutex);
    const auto* record = mIngressConnections.findPeer(peer);
    if (!record || record->protocol != ProtocolRegistry::kCanonicalProtocol ||
        !mSessions.isAuthenticated(record->identity.ownerKey,
                                   record->identity.connectionToken, record->protocol)) return {};
    auto retained = IngressLedger::retain(peer, *record);
    if (!retained) return {};
    return {record->protocol, record->sequence, std::move(retained), record->identity};
  } catch (...) {
    return {};
  }
}

void MagicStar::ObserveInventoryRequestBodies(IngressSelection<BatchedNetworkPeer> const& selected,
                                             std::string_view sourceBody, std::string_view nativeFrame) noexcept {
  try {
    const auto nativeBody = packet_adapters::InspectInventoryRequestBody(nativeFrame);
    if (nativeBody.empty()) return;
    {
      std::scoped_lock lock(mIngressMutex);
      const auto& identity = selected.connection_identity;
      if (!mIngressConnections.findUnique(selected) ||
          !mSessions.isAuthenticated(identity.ownerKey, identity.connectionToken, selected.protocol)) return;
    }
    static std::atomic<unsigned> bodies{0};
    constexpr unsigned limit = 32;
    if (bodies.load(std::memory_order_relaxed) >= limit ||
        bodies.fetch_add(1, std::memory_order_relaxed) >= limit) return;
    getSelf().getLogger().info(
        "MagicStar inventory_observation stage=request_body protocol={} sequence={} packet_id=147 "
        "source_body_hex={} native_body_hex={}",
        selected.protocol, selected.sequence,
        sourceBody.empty() ? "-" : InventoryBodyHex(sourceBody), InventoryBodyHex(nativeBody));
  } catch (...) {}
}
#endif

NetworkPeer::DataStatus native::receiveIngress(
    BatchedNetworkPeer& peer,
    std::string& outData,
    std::shared_ptr<std::chrono::steady_clock::time_point> const& timepointPtr,
    IngressReceiveOrigin const& origin
) {
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
  native::pendingWindowsLogin.clear();
#endif
  auto& plugin = MagicStar::getInstance();
  auto callback = plugin.enterNativeCallback();
  if (!callback) {
    auto status = (peer.*origin)(outData, timepointPtr);
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    if (status == NetworkPeer::DataStatus::HasData && plugin.BlocksInactiveLegacyIngress(&peer)) {
      outData.clear();
      return NetworkPeer::DataStatus::BrokenData;
    }
#endif
    return status;
  }
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
  bool observeFirstFrame;
  std::string_view pendingLoadingEnd;
  auto captured = plugin.CaptureLatestIngressSelection(&peer, observeFirstFrame, pendingLoadingEnd);
  if (!pendingLoadingEnd.empty()) {
    // Return the client's own initialization before the synthetic loading end.
    outData.assign(pendingLoadingEnd);
    if (timepointPtr) *timepointPtr = std::chrono::steady_clock::now();
    return NetworkPeer::DataStatus::HasData;
  }
#if MAGICSTAR_MANAGED_RAKNET_LAB
  if (captured.protocol == 2259 && native::offhandTrialEnabled() && plugin.TakeP2259OffhandTransaction(captured, outData)) {
    if (timepointPtr) *timepointPtr = std::chrono::steady_clock::now();
    return NetworkPeer::DataStatus::HasData;
  }
#endif
  const bool legacyInventory = captured.protocol == 2168 || captured.protocol == 2193;
  const bool observeInventory = legacyInventory && plugin.InventoryObservationEnabled();
  const bool observeBodies = plugin.InventoryRequestBodyObservationEnabled();
  const auto nativeInventory = observeBodies && !captured.peer
      ? plugin.CaptureNativeInventoryObservation(&peer) : IngressSelection<BatchedNetworkPeer>{};
  using Status = NetworkPeer::DataStatus;
  // A rejected frame has already been consumed by the native peer. Keep
  // reading its batch without starving other peers on a long run of drops.
  for (unsigned consumed = 0; consumed < 16; ++consumed) {
    Status status;
    try {
      status = (peer.*origin)(outData, timepointPtr);
    } catch (...) {
      if (!captured.peer) throw;
      plugin.RejectLatestIngressSelection(captured);
      outData.clear();
      return Status::BrokenData;
    }
    if (status != Status::HasData) {
      if (status == Status::BrokenData && UsesLegacyWorldIdentity(captured.protocol)) {
        plugin.RejectLatestIngressSelection(captured);
      }
      return status;
    }
    if (observeFirstFrame) plugin.observeIngress(&peer, outData, captured);
#if MAGICSTAR_MANAGED_RAKNET_LAB
    // Capture terminal controls before session teardown can discard their routing state.
    if (captured.protocol == 712 && native::ObserveP121Login(captured.protocol)) {
      std::size_t cursor = 0;
      const auto header = packet_adapters::wire::readVarUInt<std::uint32_t>(outData, cursor);
      if (header && *header <= 0x3fffU) {
        const auto id = *header & 0x3ffU;
        if (id == 5 || id == 156 || id == 30 || id == 47 || id == 147) {
          static std::atomic<unsigned> reports{};
          if (reports.load(std::memory_order_relaxed) < 128 &&
              reports.fetch_add(1, std::memory_order_relaxed) < 128) {
            try {
              packet_adapters::detail::PacketCursor body(std::string_view(outData).substr(cursor));
              const auto reason = id == 5 || id == 156 ? body.signed32() : -1;
              const auto severity = id == 156 ? body.signed32() : -1;
              const auto reported = id == 156 ? body.signed32() : -1;
              plugin.getSelf().getLogger().info(
                  "MagicStar trade_rx sequence={} packet_id={} bytes={} reason={} severity={} reported={}",
                  captured.sequence, id, outData.size() - cursor, reason, severity, reported);
            } catch (...) {}
          }
        }
      }
    }
#endif
    std::optional<packet_adapters::InventoryRequestObservation> inventory;
    if (observeInventory) inventory.emplace();
    std::string sourceBody;
    if (observeBodies && legacyInventory) {
      try {
        sourceBody.assign(packet_adapters::InspectInventoryRequestBody(outData));
      } catch (...) {}
    }
    status = plugin.prepareLatestIngressFrame(&peer, outData, captured, inventory ? &*inventory : nullptr);
    // Only an admitted primary Text packet reaches this point. Applying the
    // local identity here leaves every protocol's own input validation in place.
    if (status == Status::HasData && captured.peer && !outData.empty() && outData.front() == '\x09' &&
        !plugin.completeOfflinePlayerChat(captured, outData)) status = Status::NoData;
    if (status == Status::HasData) {
      if (inventory && inventory->total) plugin.ObserveInventoryRequests(captured, *inventory);
      if (!sourceBody.empty()) plugin.ObserveInventoryRequestBodies(captured, sourceBody, outData);
      if (nativeInventory.peer) plugin.ObserveInventoryRequestBodies(nativeInventory, {}, outData);
      return status;
    }
    outData.clear();
    if (status == Status::BrokenData) return status;
    if (!plugin.IsLatestLoginCurrent(captured, LatestLoginState::Forwarded)) break;
  }
  return Status::NoData;
#else
    auto status = (peer.*origin)(outData, timepointPtr);
    if (status == NetworkPeer::DataStatus::HasData) {
        plugin.observeIngress(&peer, outData);
    }
    return status;
#endif
}

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
bool MagicStar::completeOfflinePlayerChat(LatestConnectionSelection const& captured, std::string& frame) noexcept {
  try {
    std::scoped_lock lock(mIngressMutex);
    const auto* current = mIngressConnections.findUnique(captured);
    if (!current) return false;
    if (!current->offlineChat) return true;
    if (current->loginState != LatestLoginState::Forwarded ||
        mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active ||
        !mSessions.isAuthenticated(current->identity.ownerKey, current->identity.connectionToken, current->protocol))
      return false;
    packet_adapters::FillMissingOfflineChatXuid(frame, current->offlineChat->author, current->offlineChat->xuid);
    return true;
  } catch (...) {
    return false;
  }
}

NetworkPeer::DataStatus MagicStar::prepareLatestIngressFrame(
    BatchedNetworkPeer const* peer, std::string& frame,
    LatestConnectionSelection const& captured,
    packet_adapters::InventoryRequestObservation* observation) noexcept {
  using DataStatus = NetworkPeer::DataStatus;
  try {
    std::unique_lock lock(mIngressMutex);
    auto* bound = mIngressConnections.findPeer(peer);
    if (!captured.peer) {
      return bound && OwnsLatestIngress(bound->protocol, bound->loginState)
                 ? DataStatus::NoData : DataStatus::HasData;
    }
    if (!bound || !IngressLedger::matches(peer, *bound, captured)) {
      // A read can finish after the captured generation has been replaced.
      return DataStatus::NoData;
    }
    auto& record = *bound;
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
    // Recheck the transport bound to this peer with the same policy as admission.
    if (const auto* route = FindMixedNativeRoute(record.protocol)) {
      const auto lane = record.transport == NetworkIdentifier::Type::RakNet ? MixedNativeLane::RakNet :
                        record.transport == NetworkIdentifier::Type::NetherNet ? MixedNativeLane::NetherNet :
                        MixedNativeLane::Other;
      if (!route->accepts(lane)) return DataStatus::NoData;
    }
#endif
    auto retained = record.peer.lock();
    std::size_t offset = 0;
    auto header =
        packet_adapters::wire::readVarUInt<std::uint32_t>(frame, offset);
    if (observation && header) observation->packet_id = *header & 0x3ffU;
    if (record.loginState == LatestLoginState::AwaitingLogin) {
      if (mHookLifecycle.load(std::memory_order_acquire) ==
              NativeHookLifecycle::Active &&
          IsLatestLoginProtocolReady(record.protocol) && header &&
          *header == 1) {
        auto prefix = packet_adapters::InspectLoginPrefix(frame, record.protocol);
        if (prefix.status == packet_adapters::LoginFrameStatus::Ready) {
          record.loginState = LatestLoginState::Prepared;
          packet_adapters::SharedWriteLoginProtocolVersion(
              frame, prefix, ProtocolRegistry::kCanonicalProtocol);
          lock.unlock();
          const auto offline = captured.protocol == 2259 ? native::verifyOfflineLogin :
              (mLegacySelfSigned.load(std::memory_order_acquire) ? native::verifyLegacySelfSigned : nullptr);
          if (captured.protocol == 2259 || offline) {
            auto checks = native::checkLogin(captured.protocol, frame, prefix, native::verifyOnlineLogin, offline);
            try {
              if (checks.online != 0)
                getSelf().getLogger().info(
                    "MagicStar latest_login stage=online_check sequence={} protocol={} status={}",
                    captured.sequence, captured.protocol, checks.online);
              if (offline && checks.online != 1 && (captured.protocol == 2259 || checks.offline != 0))
                getSelf().getLogger().info(
                    "MagicStar latest_login stage=offline_check sequence={} protocol={} status={}",
                    captured.sequence, captured.protocol, checks.offline);
            } catch (...) {}
            if (checks.offline == native::kOfflineLoginVerified) {
              std::scoped_lock guard(mIngressMutex);
              auto* current = mIngressConnections.findUnique(captured);
              if (!current || current->loginState != LatestLoginState::Prepared) return DataStatus::NoData;
              current->offlineLogin = std::make_shared<native::OfflineLogin>(std::move(checks.proof));
            }
          }
          auto proof = native::verifyLoginEnvelope(captured.protocol, frame, prefix);
          if (proof.status == native::ProofStatus::Invalid) {
            RejectLatestIngressSelection(captured);
            return DataStatus::BrokenData;
          }
          if (proof.verified) {
            getSelf().getLogger().info("MagicStar legacy_login sequence={} protocol={} status=4",
                                       captured.sequence, captured.protocol);
            std::scoped_lock guard(mIngressMutex);
            auto* current = mIngressConnections.findUnique(captured);
            if (!current || current->loginState != LatestLoginState::Prepared) return DataStatus::NoData;
            current->verifiedLogin = std::move(proof.verified);
          }
          native::pendingWindowsLogin.prepare(frame, prefix.protocol_offset, captured);
          try {
            getSelf().getLogger().info(
                "MagicStar latest_login stage=prepared sequence={} protocol={} "
                "native_protocol={}",
                captured.sequence, captured.protocol, ProtocolRegistry::kCanonicalProtocol);
            if (native::ObserveP121Login(captured.protocol)) {
              const auto observed = native::login_shape::observe(frame, prefix);
              getSelf().getLogger().info(
                  "MagicStar latest_login stage=outer_shape sequence={} protocol={} shape={} layout={}",
                  captured.sequence, captured.protocol, observed.shape, observed.layout);
            }
          } catch (...) {} // A diagnostic failure cannot invalidate a prepared Login.
          return DataStatus::HasData;
        }
      }
      lock.unlock();
      RejectLatestIngressSelection(captured);
      return DataStatus::BrokenData;
    }
#if defined(MAGICSTAR_SHARED_WORLD)
    if (auto world = record.sharedWorld) {
      if (FindLatestLoginRecord(captured, LatestLoginState::Forwarded) != &record) return DataStatus::NoData;
      lock.unlock();
      return receiveSharedWorld(captured, world, frame);
    }
#endif
    if (P120ReadinessBit(record.protocol) && header) {
      const auto id = *header & 0x3ffU;
      if (id == 1 || id == 193) {
        lock.unlock();
        RejectLatestIngressSelection(captured);
        return DataStatus::BrokenData;
      }
      if (id == 45) {
        if (*header != id || FindLatestLoginRecord(captured, LatestLoginState::Forwarded) != &record ||
            !HasP120InitialRespawnWorldLocked(record) ||
            !packet_adapters::AcceptP120InitialRespawn(record.initialLoading, frame, record.startGameRuntimeId))
          return DataStatus::NoData;
        return DataStatus::HasData;
      }
      if (id == 5) {
        if (*header != id || FindLatestLoginRecord(captured, LatestLoginState::Forwarded) != &record ||
            !mSessions.acceptsConnectionControl(record.identity.ownerKey, record.identity.connectionToken, record.protocol))
          return DataStatus::NoData;
        std::string body;
        if (!packet_adapters::ConvertLegacyDisconnectToP2225(record.protocol, std::string_view(frame).substr(offset), body))
          return DataStatus::NoData;
        frame.replace(offset, std::string::npos, body);
        return DataStatus::HasData;
      }
    }
    const auto pre671PlainChat = [&](IngressRecord& current) -> std::optional<DataStatus> {
      using namespace packet_adapters;
      static_assert(static_cast<std::uint32_t>(MinecraftPacketIds::Text) == kP120OlderChatPacketId);
      if (!header || (*header & 0x3ffU) != kP120OlderChatPacketId) return std::nullopt;
      if (*header != kP120OlderChatPacketId || frame.size() > kP120OlderChatFrameBudget ||
          !HasP120OlderNativeChatWorldLocked(current) || !current.p120OlderChatIdentity) return DataStatus::NoData;
      const auto now = std::chrono::steady_clock::now();
      if (now < current.p120OlderNextChat) return DataStatus::NoData;
      current.p120OlderNextChat = now + std::chrono::milliseconds(500);
      std::string projected;
      if (!ProjectP120OlderChatToP2225(current.protocol, frame, *current.p120OlderChatIdentity, projected))
        return DataStatus::NoData;
      frame.swap(projected);
      return DataStatus::HasData; // Normal BDS chat routing, permissions and native filters.
    };
    const auto pre662Movement = [&](IngressRecord& current) -> std::optional<DataStatus> {
      using namespace packet_adapters;
      static_assert(static_cast<std::uint32_t>(MinecraftPacketIds::PlayerAuthInputPacket) ==
                    kP120Pre662MovementInputPacketId);
      if (!header || (*header & 0x3ffU) != kP120Pre662MovementInputPacketId) return std::nullopt;
      if (*header != kP120Pre662MovementInputPacketId || frame.size() > kP120Pre662MovementFrameBudget ||
          !HasP120Pre662NativeMovementLocked(current) ||
          !current.p120Pre662MovementBudget.take(std::chrono::steady_clock::now())) return DataStatus::NoData;
      std::string movement;
      if (ProjectP120Pre662OrdinaryMovementToP2225(static_cast<std::uint32_t>(current.protocol), frame, movement) !=
          PlayerAuthInputConversionStatus::Converted) return DataStatus::NoData;
      frame.swap(movement);
      return DataStatus::HasData; // Original BDS movement and native anti-cheat.
    };
    const auto pre662AcknowledgeSpawn = [&](IngressRecord& current) {
      auto& stage = current.p120Pre662Spawn;
      if (!packet_adapters::IsP120Pre662InitialisedFrame(static_cast<std::uint32_t>(current.protocol), frame,
          current.startGameRuntimeId, stage.spawnSubmitted(), stage.acknowledgementForwarded()) ||
          !stage.forwardClientAcknowledgement()) return false;
      current.initialLoading.confirmInitialization();
      return true;
    };
    if (UsesP618Or622Bootstrap(record.protocol)) {
      auto selected = captured;
      selected.disposition = LatestStartGameDisposition::Convert;
      auto* current = FindP618Or622PackRecordLocked(selected);
      if (current != &record || !header) return DataStatus::NoData;
      if (current->p120ShortReadOnlyTerrain.enabled() && !current->p120ShortReadOnlyTerrain.acceptsIngress(*header))
        return DataStatus::NoData;
      if (const auto chat = pre671PlainChat(*current)) return *chat;
      if (const auto movement = pre662Movement(*current)) return *movement;

      const bool p618 = UsesP618Bootstrap(record.protocol);
      if (p618 ? current->p618ResourcePacks.acceptClientHandshakeReply(frame)
               : current->p622ResourcePacks.acceptClientHandshakeReply(frame))
        return DataStatus::HasData; // Exact encrypted #4; BDS still owns authentication.
      std::string projected;
      if (p618 ? current->p618ResourcePacks.forwardClientReply(frame, projected)
               : current->p622ResourcePacks.forwardClientReply(frame, projected)) {
        frame.swap(projected);
        return DataStatus::HasData; // Only the verified empty packs and uncached profile.
      }
      if (HasP618Or622AuthenticatedWorldLocked(*current)) {
        if (*header == 113U && pre662AcknowledgeSpawn(*current))
          return DataStatus::HasData; // Genuine exact old ack; BDS still runs its initializer.
        using namespace packet_adapters;
        if (p618 ? IsP618PrimaryChunkRadiusRequest(frame) : IsP622PrimaryChunkRadiusRequest(frame))
          return DataStatus::HasData; // Exact old/native #69; BDS owns radius limits.
        using Phase = IngressRecord::P618Or622DirectoryPhase;
        const auto requestId = p618 ? kP618SubChunkRequestPacketId : kP622SubChunkRequestPacketId;
        if (*header == requestId && current->p618Or622RequestColumnSubmitted &&
            current->p618Or622ActorDirectory == Phase::Submitted &&
            current->p618Or622BiomeDirectory == Phase::Submitted &&
            (p618 ? ProjectP618SubChunkRequestToP2225(frame, projected)
                  : ProjectP622SubChunkRequestToP2225(frame, projected))) {
          current->p618Or622SubChunkRequestForwarded = true;
          current->p120Pre662Spawn.subChunkRequestForwarded();
          frame.swap(projected);
          return DataStatus::HasData; // Original BDS still checks the live level and bounds.
        }
      }
      // No inventory writes or generic fallback.
      const auto id = *header & 0x3ffU;
      if (id != 4 && id != 8 && id != 129) return DataStatus::NoData;
      lock.unlock();
      RejectLatestIngressSelection(selected);
      return DataStatus::BrokenData;
    }
    if (UsesP630Bootstrap(record.protocol)) {
      auto selected = captured;
      selected.disposition = LatestStartGameDisposition::Convert;
      auto* current = FindP630PackRecordLocked(selected);
      if (current != &record || !header) return DataStatus::NoData;
      if (current->p120ShortReadOnlyTerrain.enabled() && !current->p120ShortReadOnlyTerrain.acceptsIngress(*header))
        return DataStatus::NoData;
      if (const auto chat = pre671PlainChat(*current)) return *chat;
      if (const auto movement = pre662Movement(*current)) return *movement;

      if (current->p630ResourcePacks.acceptClientHandshakeReply(frame))
        return DataStatus::HasData; // Real unchanged encrypted #4; BDS owns verification.
      std::string projected;
      if (current->p630ResourcePacks.forwardClientReply(frame, projected)) {
        frame.swap(projected);
        return DataStatus::HasData;
      }
      if (HasP630AuthenticatedWorldLocked(*current)) {
        if (*header == 113U && pre662AcknowledgeSpawn(*current))
          return DataStatus::HasData; // Genuine exact old ack; BDS still runs its initializer.
        if (packet_adapters::InspectP671PostPackControl(frame, current->startGameRuntimeId, false, false) ==
            packet_adapters::P671PostPackControl::Radius)
          return DataStatus::HasData; // Exact 630 signed radius and raw U8 cap.
        if (*header == packet_adapters::kP630SubChunkRequestPacketId && current->p630RequestColumnSubmitted &&
            packet_adapters::ProjectP630SubChunkRequestToP2225(frame, projected)) {
          current->p630SubChunkRequestForwarded = true;
          current->p120Pre662Spawn.subChunkRequestForwarded();
          frame.swap(projected);
          return DataStatus::HasData; // BDS still owns range checks and the actual reply.
        }
      }
      const auto id = *header & 0x3ffU;
      if (id != 4 && id != 8 && id != 129) return DataStatus::NoData;
      lock.unlock();
      RejectLatestIngressSelection(selected);
      return DataStatus::BrokenData;
    }
    if (UsesP649Bootstrap(record.protocol)) {
      auto selected = captured;
      selected.disposition = LatestStartGameDisposition::Convert;
      auto* current = FindP649PackRecordLocked(selected);
      if (current != &record || !header) return DataStatus::NoData;
      if (current->p649ReadOnlyTerrain.enabled() &&
          (!current->p649ReadOnlyTerrain.acceptsIngress(*header) || *header == 144U)) return DataStatus::NoData;
      if (const auto chat = pre671PlainChat(*current)) return *chat;

      if (current->p649ResourcePacks.acceptClientHandshakeReply(frame)) {
        return DataStatus::HasData; // Exact, unchanged #4 for the native verifier.
      }
      std::string projected;
      if (current->p649ResourcePacks.forwardClientReply(frame, projected)) {
        frame.swap(projected);
        return DataStatus::HasData;
      }
      if (HasP649AuthenticatedWorldLocked(*current)) {
        if (*header == 113U && pre662AcknowledgeSpawn(*current))
          return DataStatus::HasData; // Genuine exact old ack; BDS still runs its initializer.
        const auto control = packet_adapters::InspectP671PostPackControl(
            frame, current->startGameRuntimeId, false, false);
        if (control == packet_adapters::P671PostPackControl::Radius)
          return DataStatus::HasData; // Exact 649 #69; BDS still owns radius limits.
        if (*header == packet_adapters::kP649SubChunkRequestPacketId && current->p649LevelChunkSubmitted &&
            packet_adapters::ProjectP649SubChunkRequestToP2225(frame, projected)) {
          current->p120Pre662Spawn.subChunkRequestForwarded();
          frame.swap(projected);
          return DataStatus::HasData;
        }
      }
      // No ordinary movement until the 649 correction format is independently resolved.
      const auto id = *header & 0x3ffU;
      if (id != 4 && id != 8 && id != 129) return DataStatus::NoData;
      lock.unlock();
      RejectLatestIngressSelection(selected);
      return DataStatus::BrokenData;
    }
    if (UsesP662Bootstrap(record.protocol)) {
      auto selected = captured;
      selected.disposition = LatestStartGameDisposition::Convert;
      auto* current = FindP662PackRecordLocked(selected);
      if (current != &record || !header) return DataStatus::NoData;
      if (current->p662ReadOnlyTerrain.enabled() && !current->p662ReadOnlyTerrain.acceptsIngress(*header))
        return DataStatus::NoData;
      if (const auto chat = pre671PlainChat(*current)) return *chat;

      using namespace packet_adapters;
      static_assert(static_cast<std::uint32_t>(MinecraftPacketIds::PlayerAuthInputPacket) == kP662MovementInputPacketId);
      if ((*header & 0x3ffU) == kP662MovementInputPacketId) {
        // Don't buffer early input or forward part of a mixed action.
        if (*header != kP662MovementInputPacketId || frame.size() > kP662MovementFrameBudget ||
            !HasP662NativeMovementLocked(*current) ||
            !current->p662MovementBudget.take(std::chrono::steady_clock::now())) return DataStatus::NoData;
        std::string movement;
        if (ProjectP662OrdinaryMovementToP2225(frame, movement) != PlayerAuthInputConversionStatus::Converted)
          return DataStatus::NoData;
        frame.swap(movement);
        return DataStatus::HasData; // BDS still owns movement, world access and anti-cheat.
      }
      if (current->p662ResourcePacks.acceptClientHandshakeReply(frame)) {
        return DataStatus::HasData; // Real #4, unchanged; only BDS authenticates it.
      }
      std::string projected;
      if (current->p662ResourcePacks.forwardClientReply(frame, projected)) {
        frame.swap(projected);
        return DataStatus::HasData;
      }
      if (HasP662AuthenticatedWorldLocked(*current)) {
        auto& phase = current->p662Bootstrap;
        if (const auto control = packet_adapters::InspectP671PostPackControl(
              frame, current->startGameRuntimeId, phase.spawnForwarded, phase.localInitialisationForwarded)) {
          // Pinned 662 #69 (ZigZag32 and raw U8) and #113 (VarUInt64) match.
          if (*control == packet_adapters::P671PostPackControl::Initialised) {
            phase.localInitialisationForwarded = true;
            current->initialLoading.confirmInitialization();
          }
          return DataStatus::HasData;
        }
        if (*header == packet_adapters::kP662SubChunkRequestPacketId && phase.levelChunkForwarded &&
            packet_adapters::ProjectP662SubChunkRequestToP2225(frame, projected)) {
          // This is only a preview phase witness after the matching
          // request-mode #58 submission, not a receipt or a spawn shortcut.
          if (current->p662ReadOnlyTerrain.enabled()) {
            packet_adapters::detail::ChunkCursor request(frame);
            if (request.Var32() == 175 && request.Signed32() == 0 && request.Valid())
              current->p120Pre662Spawn.subChunkRequestForwarded();
          }
          frame.swap(projected);
          return DataStatus::HasData;
        }
      }
      // No other gameplay or inventory writes. A malformed/out-of-order
      // handshake is terminal to this peer.
      const auto id = *header & 0x3ffU;
      if (id != 4 && id != 8 && id != 129) return DataStatus::NoData;
      lock.unlock();
      RejectLatestIngressSelection(selected);
      return DataStatus::BrokenData;
    }
    if (record.protocol == 671) {
      auto selected = captured;
      selected.disposition = LatestStartGameDisposition::Convert;
      auto* current = FindP671PackRecordLocked(selected);
      if (current != &record) return DataStatus::NoData;
      if (current->p671ReadOnlyTerrain.enabled() &&
          (!header || !current->p671ReadOnlyTerrain.acceptsIngress(*header))) return DataStatus::NoData;
      static_assert(static_cast<std::uint32_t>(MinecraftPacketIds::Text) == packet_adapters::kP671ChatPacketId);
      if (header && (*header & 0x3ffU) == packet_adapters::kP671ChatPacketId) {
        if (*header != packet_adapters::kP671ChatPacketId || !HasP671NativeMovementLocked(*current) ||
            !current->p671ChatIdentity) return DataStatus::NoData;
        const auto now = std::chrono::steady_clock::now();
        if (now < current->p671NextChat) return DataStatus::NoData;
        current->p671NextChat = now + std::chrono::milliseconds(500);
        std::string message;
        if (!packet_adapters::ProjectP671SelfChatToP2225(frame, *current->p671ChatIdentity, message))
          return DataStatus::NoData;
        frame.swap(message);
        return DataStatus::HasData; // BDS still handles native chat, filters and permissions.
      }
      static_assert(static_cast<std::uint32_t>(MinecraftPacketIds::PlayerAuthInputPacket) ==
                    packet_adapters::kP671MovementInputPacketId);
      if (header && (*header & 0x3ffU) == packet_adapters::kP671MovementInputPacketId) {
        // Old clients may start sending inputs before they are initialized.
        // Do not queue or replay them, and do not strip the unsupported
        // capabilities of a mixed movement/action packet to make it pass.
        if (*header != packet_adapters::kP671MovementInputPacketId ||
            frame.size() > packet_adapters::kP671MovementFrameBudget ||
            !HasP671NativeMovementLocked(*current) ||
            !current->p671MovementBudget.take(std::chrono::steady_clock::now())) return DataStatus::NoData;
        std::string movement;
        if (packet_adapters::ProjectP671OrdinaryMovementToP2225(frame, movement) !=
            packet_adapters::PlayerAuthInputConversionStatus::Converted) return DataStatus::NoData;
        frame.swap(movement);
        return DataStatus::HasData; // Original native movement handler and anti-cheat still run.
      }
      static_assert(static_cast<std::uint32_t>(MinecraftPacketIds::ClientToServerHandshake) == 4);
      if (current->p671ResourcePacks.acceptClientHandshakeReply(frame))
        return DataStatus::HasData; // Preserve the genuine no-body reply for native verification.
      std::string projected;
      if (current->p671ResourcePacks.forwardClientReply(frame, projected)) {
        frame.swap(projected);
        return DataStatus::HasData; // BDS still decides the outcome of the genuine reply.
      }
      if (HasP671AuthenticatedWorldLocked(*current)) {
        if (const auto control = packet_adapters::InspectP671PostPackControl(
              frame, current->startGameRuntimeId,
              current->p671PlayerSpawnSent, current->p671InitialisedForwarded)) {
          if (*control == packet_adapters::P671PostPackControl::Initialised) {
            current->p671InitialisedForwarded = true;
            current->initialLoading.confirmInitialization();
          }
          return DataStatus::HasData; // Exact old #69/#113 body; retain the client's frame.
        }
        if (header == 175 && current->p671LevelChunkSent &&
            packet_adapters::ProjectP671SubChunkRequestToP2225(frame, projected)) {
          if (current->p671ReadOnlyTerrain.enabled() &&
              (current->p671ExplicitRenderPrimaryPreview || current->p671ExactWaterOverlayPreview)) {
            packet_adapters::detail::ChunkCursor request(frame);
            if (request.Var32() == 175 && request.Signed32() == 0 && request.Valid())
              current->p671TerrainWitness.subChunkRequestForwarded();
          }
          frame.swap(projected);
          return DataStatus::HasData;
        }
      }
      lock.unlock();
      RejectLatestIngressSelection(selected);
      return DataStatus::BrokenData;
    }
    if (record.protocol == 2259) {
      using namespace packet_adapters::p2259;
      if (!header || *header > 0x3ff || *header == 1 || *header == 193) return DataStatus::NoData;
      auto selected = captured;
      selected.disposition = LatestStartGameDisposition::Convert;
      const auto playerRuntime = record.startGameRuntimeId;
      const auto current = [&] {
        const auto* active = FindLegacyWorldRecord(selected.connection_identity, selected);
        if (!active) return false;
        if (BootstrapRequest(*header)) return true;
        if (*header == 5 || packet_adapters::IsAnnouncedPlayerRequest(*header)) {
          if (*header != 5 && (!playerRuntime || !active->startGameForwarded ||
                              active->startGameRuntimeId != playerRuntime)) return false;
          return mSessions.acceptsConnectionControl(active->identity.ownerKey, active->identity.connectionToken, 2259);
        }
        return active->startGameForwarded && active->authenticated_player && active->startGameRuntimeId == playerRuntime &&
               active->authenticated_player->runtime_id == active->startGameRuntimeId &&
               mSessions.isAuthenticated(active->identity.ownerKey, active->identity.connectionToken, 2259);
      };
      if (!current()) return DataStatus::NoData;
      lock.unlock();
      std::string target;
      static const bool observeShield = native::DiagnosticRequested("MAGICSTAR_SHIELD_OBSERVATION");
      SwapOffhandObservation swap;
      const auto source = std::string_view(frame).substr(offset);
      if (*header == 4 || *header == 5) {
        // These frames precede authentication and can be repeated by an untrusted peer.
        static std::atomic<unsigned> reports{};
        if (reports.load(std::memory_order_relaxed) < 256 &&
            reports.fetch_add(1, std::memory_order_relaxed) < 256) {
          try {
            packet_adapters::detail::PacketCursor body(source);
            const auto reason = *header == 5 ? body.signed32() : -1;
            getSelf().getLogger().info(
                "MagicStar latest_login stage=client_control sequence={} protocol=2259 packet_id={} reason={}",
                selected.sequence, *header, body.valid() ? reason : -1);
          } catch (...) {}
        }
      }
      const auto route = ProjectRequest(*header, source, target, playerRuntime, *header == 144 ? &swap : nullptr);
      if (route == Ingress::Discard) {
        static native::LegacyPacketObservation observation2259;
        observation2259.note(getSelf(), 2259, *header, "request_discarded");
        return DataStatus::NoData;
      }
      if (route == Ingress::Projected) target.insert(0, frame, 0, offset);
      std::string_view capture = "disabled";
#if MAGICSTAR_MANAGED_RAKNET_LAB
      std::optional<std::uint64_t> clientTick;
      if (*header == 144 && native::offhandTrialEnabled()) {
        packet_adapters::detail::PlayerAuthInputCursor cursor(source);
        if (auto input = packet_adapters::detail::readPlayerAuthInputPrefix(cursor)) clientTick = input->clientTick;
      }
#endif
      lock.lock();
      if (!current()) return DataStatus::NoData;
#if MAGICSTAR_MANAGED_RAKNET_LAB
      if (clientTick) {
        auto* active = FindLegacyWorldRecord(selected.connection_identity, selected);
        std::optional<P2259OffhandSwap::Hands> hands;
        capture = "ineligible";
        if (swap.removed && !swap.itemInteraction && !swap.stackRequest &&
            std::this_thread::get_id() == mLatestLevelThread && active->authenticated_player) {
          const auto expected = *active->authenticated_player;
          lock.unlock();
          hands = CaptureP2259Hands(expected, selected.connection_identity);
          capture = hands ? "ready" : "unsupported_hands";
          lock.lock();
          if (!current()) return DataStatus::NoData;
          active = FindLegacyWorldRecord(selected.connection_identity, selected);
          if (active->authenticated_player != expected) return DataStatus::NoData;
        }
        active->offhandSwap.observe(*clientTick, mLatestPositionTick.load(std::memory_order_relaxed), hands);
      }
#endif
      if (route == Ingress::Projected) frame.swap(target);
      if (observeShield && swap.removed) {
        lock.unlock();
        static std::atomic<unsigned> observations{};
        if (observations.load(std::memory_order_relaxed) < 32 &&
            observations.fetch_add(1, std::memory_order_relaxed) < 32) {
          try {
            getSelf().getLogger().info(
                "MagicStar swap_offhand sequence={} protocol=2259 packet_id=144 disposition=removed "
                "item_interaction={} stack_request={} capture={}",
                captured.sequence, swap.itemInteraction, swap.stackRequest, capture);
          } catch (...) {} // A failed observation must not discard an accepted movement packet.
        }
      }
      return DataStatus::HasData;
    }
    if (record.protocol == 2193) {
      return PrepareP2193Ingress(record, captured, frame, header, offset,
                                std::move(lock), observation);
    }
    if (record.protocol == 2168) {
      return PrepareP2168Ingress(record, captured, std::move(retained), frame,
                                 std::move(lock), observation);
    }
    if (record.protocol == 975 || UsesP944ItemBinding(record.protocol)) {
      P2168IngressSelection snapshot;
      snapshot.connection = captured;
      snapshot.connection.disposition = LatestStartGameDisposition::Convert;
      if (!FindLegacyWorldRecord(record.identity, snapshot.connection)) return DataStatus::NoData;
      snapshot.connection.p975_item_binding = record.p975_inventory.binding();
      snapshot.connection.p944_item_binding = record.p944_inventory.binding();
      if (record.startGameForwarded) snapshot.player_runtime_id = record.startGameRuntimeId;
      snapshot.authenticated_player = record.authenticated_player;
      snapshot.simulation_thread = mLatestLevelThread;
      lock.unlock();
      return UsesP944ItemBinding(snapshot.connection.protocol)
          ? PrepareP944Ingress(snapshot, frame) : PrepareP975Ingress(snapshot, frame);
    }
    if (record.protocol == 1001) {
      return PrepareP1001Ingress(record, captured, retained, frame, header, offset, std::move(lock));
    }
    lock.unlock();
    RejectLatestIngressSelection(captured);
    getSelf().getLogger().warn(
        "MagicStar latest_login stage=frame_rejected sequence={} protocol={}",
        captured.sequence, captured.protocol);
    return DataStatus::BrokenData;
  } catch (...) {
    RejectLatestIngressSelection(captured);
    return DataStatus::BrokenData;
  }
}
#endif

} // namespace magicstar
