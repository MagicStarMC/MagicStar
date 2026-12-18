#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkHookEntrypoints.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "MagicStar/Native/DiagnosticEnvironment.h"
#    include "MagicStar/Native/P121WindowsLogin.h"
#    include "MagicStar/Native/P1219xLoginShape.h"
#    include "MagicStar/PacketAdapters/Common/InventoryFeedbackObservation.h"
#    include "MagicStar/PacketAdapters/Common/LoginFrame.h"
#    include "MagicStar/PacketAdapters/P2259/P2259Routes.h"
#    include "MagicStar/Native/LegacyPacketObservation.h"
#    include "ll/api/mod/NativeMod.h"
#endif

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
    // Both original acknowledgements have already been returned to BDS by this receive hook.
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
    std::optional<packet_adapters::InventoryRequestObservation> inventory;
    if (observeInventory) inventory.emplace();
    std::string sourceBody;
    if (observeBodies && legacyInventory) {
      try {
        sourceBody.assign(packet_adapters::InspectInventoryRequestBody(outData));
      } catch (...) {}
    }
    status = plugin.prepareLatestIngressFrame(&peer, outData, captured, inventory ? &*inventory : nullptr);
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
    if ((record.protocol == 2193 && record.transport != NetworkIdentifier::Type::RakNet) ||
        (record.protocol == 2259 && record.transport != NetworkIdentifier::Type::NetherNet))
      return DataStatus::NoData;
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
