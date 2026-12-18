#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "MagicStar/Native/ItemRegistryAccess.h"
#    include "MagicStar/Native/LegacyPacketObservation.h"
#    include "MagicStar/Native/LoadedBlockAccess.h"
#    include "MagicStar/PacketAdapters/P1001/P1001AnvilDamage.h"
#    include "MagicStar/PacketAdapters/P1001/P1001Ingress.h"
#    include "MagicStar/PacketAdapters/P1001/P1001InventoryTransaction.h"
#    include "MagicStar/PacketAdapters/P1001/P1001ItemStackRequest.h"
#    include "MagicStar/PacketAdapters/P2168/P2168BossEvent.h"
#    include "MagicStar/PacketAdapters/P975/P975PlayerPresentation.h"
#    include "MagicStar/PacketAdapters/P2225/P2225Animate.h"
#    include "MagicStar/PacketAdapters/P2225/P2225ChunkDelivery.h"
#    include "MagicStar/PacketAdapters/P2225/P2225PlayerAuthInput.h"
#    include "MagicStar/PacketAdapters/P2225/P2225PlayerMovement.h"
#    include "MagicStar/PacketAdapters/P2225/P2225ResourcePacks.h"
#    include "ll/api/mod/NativeMod.h"

namespace magicstar {

NetworkPeer::DataStatus MagicStar::PrepareP1001Ingress(
    IngressRecord& record, LatestConnectionSelection const& captured,
    const std::shared_ptr<BatchedNetworkPeer>& retained, std::string& frame,
    std::optional<std::uint32_t> header, std::size_t offset,
    std::unique_lock<std::mutex> lock) {
  using DataStatus = NetworkPeer::DataStatus;
  using Route = packet_adapters::P1001IngressRoute;
  const auto reject = [&] {
    lock.unlock();
    RejectLatestIngressSelection(captured);
    getSelf().getLogger().warn(
        "MagicStar latest_login stage=frame_rejected sequence={} protocol={}",
        captured.sequence, captured.protocol);
    return DataStatus::BrokenData;
  };
  if (!retained || retained.get() != captured.peer.get() ||
      !header || *header > 0x3fffU) return reject();
  if (FindLatestLoginRecord(captured, LatestLoginState::Forwarded) != &record)
    return DataStatus::NoData;

  const auto packetId = *header & 0x3ffU;
  const auto route = packet_adapters::ClassifyP1001Ingress(*header);
  const auto discard = [&] {
    lock.unlock();
    static native::LegacyPacketObservation observation;
    observation.note(getSelf(), 1001, packetId, "request_discarded");
    return DataStatus::NoData;
  };
  if (route == Route::RejectHandshake) return reject();
  if (route == Route::Discard) return discard();

  const auto session = mSessions.lookup(record.identity.ownerKey);
  if (!session || session->protocol != 1001 ||
      session->connectionToken != record.identity.connectionToken ||
      (session->state != SessionState::LoginForwarded &&
       session->state != SessionState::Authenticated)) return DataStatus::NoData;

  const auto body = std::string_view(frame).substr(offset);
  if (route == Route::Bootstrap) {
    if (packet_adapters::ValidateP1001BootstrapRequest(packetId, frame, body))
      return DataStatus::HasData;
    return packetId == 4 ? reject() : discard();
  }

  const auto worldReady = mLatestStartGameReady.load(std::memory_order_acquire);
  const auto authenticated = session->state == SessionState::Authenticated;
  const auto runtime = record.startGameForwarded ? record.startGameRuntimeId : 0;
  if (route == Route::AnnouncedPlayer) {
    if (!worldReady || !packet_adapters::ValidateAnnouncedPlayerRequest(packetId, body, runtime))
      return discard();
    if (packetId == 312 && authenticated && !record.loadingEndTick &&
        body == std::string_view{"\x04\0", 2}) {
      record.loadingEndTick = mLatestPositionTick.load(std::memory_order_relaxed);
    }
    return DataStatus::HasData;
  }

  std::string converted;
  if (route == Route::ResourceResponse) {
    const auto originalSize = frame.size();
    const bool accepted = worldReady && packet_adapters::convertP1001ResourcePackResponseToP2225(
        frame, converted) == packet_adapters::ResourcePackConversionStatus::Converted;
    auto status = DataStatus::HasData;
    if (accepted) {
      frame.swap(converted);
      lock.unlock();
    } else {
      status = reject();
    }
    getSelf().getLogger().info(
        "MagicStar latest_resource_packs stage=response packet_id=8 bytes={} "
        "target_bytes={} status={}",
        originalSize, frame.size(), accepted ? "converted" : "rejected");
    return status;
  }
  if (route == Route::ChunkControl) {
    if (!worldReady || packet_adapters::convertP1001ChunkControlToP2225(frame, converted) !=
            packet_adapters::P2225ChunkConversionStatus::Converted) return discard();
    frame.swap(converted);
    return DataStatus::HasData;
  }

  if (!worldReady || !authenticated || runtime == 0) return DataStatus::NoData;
  if ((packetId == 332 || packetId == 343) && !HasMatchingSpawnedPlayer(record)) return DataStatus::NoData;
  if (route == Route::BodyConversion) {
    // Diagnostics may span a MiB. Parse outside the shared lock and reselect the
    // same authenticated world before publishing; record may no longer exist.
    lock.unlock();
    const bool valid = packet_adapters::ConvertP1001RequestBody(packetId, body, converted);
    if (valid) converted.insert(0, frame, 0, offset);
    lock.lock();
    if (!valid) return discard();
    const auto* active = FindLatestLoginRecord(captured, LatestLoginState::Forwarded);
    if (!active || !mLatestStartGameReady.load(std::memory_order_acquire) ||
        !active->startGameForwarded || active->startGameRuntimeId != runtime ||
        (packetId == 343 && !HasMatchingSpawnedPlayer(*active)) ||
        !mSessions.isAuthenticated(active->identity.ownerKey, active->identity.connectionToken, 1001))
      return DataStatus::NoData;
    frame.swap(converted);
    return DataStatus::HasData;
  }
  if (route == Route::BoundPlayer) {
    if (!record.authenticated_player || record.authenticated_player->runtime_id != runtime) return discard();
    const auto player = *record.authenticated_player;
    const auto unique = record.startGamePlayerUniqueId;
    lock.unlock();
    const bool valid = packetId == 74
        ? unique && packet_adapters::ConvertP2168BossEventToP2225(body, *unique, converted)
        : body.size() >= 16 && packet_adapters::detail::p2225RosterPackUuid(body.substr(0, 16)) == player.uuid &&
          packet_adapters::ConvertP975PlayerSkinToP2225(body, converted) ==
              packet_adapters::P975PresentationStatus::kConverted;
    lock.lock();
    auto* active = FindLatestLoginRecord(captured, LatestLoginState::Forwarded);
    if (!valid || !active || active->authenticated_player != player || active->startGamePlayerUniqueId != unique ||
        active->startGameRuntimeId != runtime || !mSessions.isAuthenticated(
            active->identity.ownerKey, active->identity.connectionToken, 1001)) return discard();
    converted.insert(0, frame, 0, offset);
    frame.swap(converted);
    return DataStatus::HasData;
  }
  if (route == Route::Gameplay) {
    return packet_adapters::ValidateP1001GameplayRequest(packetId, frame, body, runtime)
        ? DataStatus::HasData : discard();
  }
  if (!packet_adapters::P1001InputNamesPlayer(packetId, body, runtime)) return discard();
  if (route == Route::InputConversion) {
    const P1001InputSnapshot selected{runtime, mLatestLevelThread, worldReady};
    lock.unlock();
    return PrepareP1001InputFrame(captured, selected, *header, frame);
  }

  bool accepted = false;
  switch (packetId) {
  case 19:
    accepted = packet_adapters::convertP1001MovePlayerFrameToP2225(frame, converted) ==
               packet_adapters::PlayerMovementConversionStatus::Converted;
    break;
  case 44:
    accepted = packet_adapters::convertP1001AnimateFrameToP2225(frame, converted) ==
               packet_adapters::AnimateConversionStatus::Converted;
    break;
  case 141:
    accepted = packet_adapters::convertP1001AnvilDamageFrameToP2225(frame, converted) ==
               packet_adapters::AnvilDamageConversionStatus::Converted;
    break;
  default:
    break;
  }
  if (!accepted) return discard();
  frame.swap(converted);
  return DataStatus::HasData;
}

NetworkPeer::DataStatus MagicStar::PrepareP1001InputFrame(
    LatestConnectionSelection const& selected, P1001InputSnapshot const& snapshot,
    std::uint32_t header, std::string& frame) noexcept {
  using DataStatus = NetworkPeer::DataStatus;
  using TransactionStatus = packet_adapters::P2225InventoryConversionStatus;
  using InventoryStatus = packet_adapters::ItemStackRequestConversionStatus;
  using MovementStatus = packet_adapters::PlayerAuthInputConversionStatus;
  const auto packetId = header & 0x3ffU;
  const auto originalSize = frame.size();
  try {
    const auto currentRecordLocked = [&]() -> IngressRecord* {
      auto* record = FindLatestLoginRecord(selected, LatestLoginState::Forwarded);
      if (!record || mLatestStartGameReady.load(std::memory_order_acquire) != snapshot.world_ready ||
          (record->startGameForwarded ? record->startGameRuntimeId : 0) != snapshot.announced_runtime_id) {
        return nullptr;
      }
      return record;
    };
    const auto authenticatedLocked = [&](IngressRecord const& record) {
      return mSessions.isAuthenticated(record.identity.ownerKey, record.identity.connectionToken, 1001);
    };

    bool staleWorldSelection = false;
    const auto readBlock = [&](std::array<std::int32_t, 3> const& coordinates)
        -> std::optional<std::uint32_t> {
      // The loaded-block lookup belongs to the primary player's simulation thread.
      if ((header >> 10) != 0 || snapshot.announced_runtime_id == 0 ||
          std::this_thread::get_id() != snapshot.simulation_thread) return std::nullopt;
      {
        std::scoped_lock lock(mIngressMutex);
        const auto* record = currentRecordLocked();
        if (!record) {
          staleWorldSelection = true;
          return std::nullopt;
        }
        if (mLatestLevelThread != snapshot.simulation_thread || !authenticatedLocked(*record))
          return std::nullopt;
      }
      return native::ReadLoadedPlayerBlockNetworkId(snapshot.announced_runtime_id, coordinates);
    };

    auto transactionStatus = TransactionStatus::Unsupported;
    auto inventoryStatus = InventoryStatus::Unsupported;
    auto movementStatus = MovementStatus::Malformed;
    packet_adapters::P1001ItemStackRequestDiagnostics inventoryCounts;
    packet_adapters::P1001ActorInteraction interaction;
    std::string converted;
    bool accepted = false;
    bool conversionFailed = false;
    try {
      if (snapshot.world_ready && packetId == 147) {
        inventoryStatus = packet_adapters::convertP1001ItemStackRequestFrameToP2225(
            frame, converted, &inventoryCounts, native::ResolveNumericItem);
        accepted = inventoryStatus == InventoryStatus::Converted;
      } else if (snapshot.world_ready) {
        const packet_adapters::P1001TransactionResolvers resolvers{native::ResolveNumericItem, readBlock};
        if (packetId == 30 || packetId == 31) {
          transactionStatus =
              packetId == 30
                  ? packet_adapters::convertP1001InventoryTransactionFrameToP2225(frame, converted, resolvers, &interaction)
                  : packet_adapters::convertP1001MobEquipmentFrameToP2225(frame, converted, resolvers);
          accepted = transactionStatus == TransactionStatus::Converted;
        } else {
          movementStatus = packet_adapters::convertP1001PlayerAuthInputToP2225(frame, converted, resolvers);
          accepted = movementStatus == MovementStatus::Converted;
        }
      }
    } catch (...) {
      conversionFailed = true;
    }

    bool inventoryObserved = false;
    bool firstMovement = false;
    std::optional<std::uint64_t> attackTick;
    {
      std::scoped_lock lock(mIngressMutex);
      auto* record = currentRecordLocked();
      if (staleWorldSelection || !record || !authenticatedLocked(*record)) {
        return DataStatus::NoData;
      }
      if (packetId == 144 && movementStatus == MovementStatus::OmitFrame) return DataStatus::NoData;
      if ((packetId == 30 || packetId == 147) && record->inventoryObservations < 16) {
        ++record->inventoryObservations;
        inventoryObserved = true;
      }
      if (accepted) {
        frame.swap(converted);
        if (packetId == 144) {
          firstMovement = !record->movementFrameObserved;
          record->movementFrameObserved = true;
        }
        // Queue only scalar identity. Native actor reads belong to the attack event.
        if (interaction.runtimeId != 0 && interaction.action == 1 && record->attackObservations < 16 &&
            (header >> 10) == 0 && snapshot.announced_runtime_id != 0 &&
            mLatestMovementProbeEnabled.load(std::memory_order_acquire)) {
          attackTick = mLatestPositionTick.load(std::memory_order_relaxed);
          record->attackRuntimeId = interaction.runtimeId;
          record->attackInputTick = *attackTick;
          ++record->attackObservations;
        }
      } else {
        MarkLatestClosing(*record, selected);
      }
    }

    if (conversionFailed) return DataStatus::BrokenData;
    const auto sequence = selected.sequence;
    if (attackTick) {
      getSelf().getLogger().info(
          "MagicStar p1001 attack_probe status=input_observed connection={} target={} tick={}",
          sequence, interaction.runtimeId, *attackTick);
    }
    if (accepted && packetId == 144) noteLatestMovementInput(selected.peer.get(), sequence);
    if (inventoryObserved || (!accepted && packetId != 144)) {
      getSelf().getLogger().info(
          "MagicStar latest_inventory_request stage=ingress sequence={} "
          "packet_id={} disposition={} status={} bytes={} target_bytes={} "
          "requests={} actions={} first_action={} unsupported_action={}",
          sequence, packetId, accepted ? "converted" : "rejected",
          packetId == 30 || packetId == 31 ? static_cast<int>(transactionStatus) : static_cast<int>(inventoryStatus),
          originalSize, frame.size(), inventoryCounts.requests, inventoryCounts.actions,
          inventoryCounts.firstAction, inventoryCounts.unsupportedAction);
    }
    if (firstMovement) {
      getSelf().getLogger().info(
          "MagicStar latest_player_input stage=format_converted sequence={} "
          "count=1 bytes={} target_bytes={}", sequence, originalSize, frame.size());
    } else if (packetId == 144 && !accepted) {
      getSelf().getLogger().warn(
          "MagicStar latest_player_input stage=format_rejected sequence={} "
          "status={} bytes={}", sequence, static_cast<int>(movementStatus), originalSize);
    }
    if (!accepted) {
      getSelf().getLogger().warn(
          "MagicStar latest_login stage=frame_rejected sequence={} protocol={}", sequence, selected.protocol);
    }
    return accepted ? DataStatus::HasData : DataStatus::BrokenData;
  } catch (...) {
    RejectLatestIngressSelection(selected);
    return DataStatus::BrokenData;
  }
}

} // namespace magicstar
#endif
