#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "MagicStar/Native/ItemRegistryAccess.h"
#    include "MagicStar/Native/LoadedBlockAccess.h"
#    include "MagicStar/PacketAdapters/P1001AnvilDamage.h"
#    include "MagicStar/PacketAdapters/P1001InventoryTransaction.h"
#    include "MagicStar/PacketAdapters/P1001ItemStackRequest.h"
#    include "MagicStar/PacketAdapters/P2225Animate.h"
#    include "MagicStar/PacketAdapters/P2225ChunkDelivery.h"
#    include "MagicStar/PacketAdapters/P2225PlayerAuthInput.h"
#    include "MagicStar/PacketAdapters/P2225PlayerMovement.h"
#    include "MagicStar/PacketAdapters/P2225ResourcePacks.h"
#    include "ll/api/mod/NativeMod.h"
#    include "mc/network/MinecraftPacketIds.h"
#    include "mc/network/packet/ServerboundLoadingScreenPacketType.h"

namespace magicstar {

NetworkPeer::DataStatus MagicStar::PrepareP1001Ingress(
    IngressRecord& record, LatestConnectionSelection const& captured,
    const std::shared_ptr<BatchedNetworkPeer>& retained, std::string& frame,
    std::optional<std::uint32_t> header, std::size_t offset,
    std::unique_lock<std::mutex> lock) {
  using DataStatus = NetworkPeer::DataStatus;
  const auto sequence = record.sequence;
  bool accepted = false;
  bool resourceResponse = false;
  bool positionRejected = false;
  bool chunkRejected = false;
  std::uint32_t chunkPacketId = 0;
  auto chunkStatus = packet_adapters::P2225ChunkConversionStatus::Malformed;
  auto positionStatus = packet_adapters::PlayerMovementConversionStatus::Malformed;
  const auto originalSize = frame.size();
  if (retained && retained.get() == captured.peer.get() &&
      mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Active &&
      mLatestLoginReady.load(std::memory_order_acquire) && header &&
      *header <= 0x3fffU) {
    if (record.loginState == LatestLoginState::Forwarded) {
      const auto packetId = *header & 0x3ffU;
      if (packetId == 30 || packetId == 31 || packetId == 147 || packetId == 144) {
        if (!FindLatestLoginRecord(captured, LatestLoginState::Forwarded)) return DataStatus::NoData;
        const P1001InputSnapshot selected{
            record.startGameForwarded ? record.startGameRuntimeId : 0,
            mLatestLevelThread,
            mLatestStartGameReady.load(std::memory_order_acquire)};
        lock.unlock();
        return PrepareP1001InputFrame(captured, selected, *header, frame);
      }
      accepted = packetId != 1 && packetId != 193;
      // Observe only the complete primary-client End with no optional ID.
      // Unknown forms keep the existing native delivery path.
      if (*header ==
              static_cast<std::uint32_t>(
                  MinecraftPacketIds::ServerboundLoadingScreenPacket) &&
          frame.size() - offset == 2 &&
          static_cast<unsigned char>(frame[offset]) ==
              2U *
                  static_cast<unsigned>(ServerboundLoadingScreenPacketType::
                                            EndLoadingScreen) &&
          frame[offset + 1] == 0 && !record.loadingEndTick &&
          record.startGameForwarded && record.startGameRuntimeId != 0 &&
          !record.peer.owner_before(retained) &&
          !retained.owner_before(record.peer) &&
          mLatestStartGameReady.load(std::memory_order_acquire)) {
        auto session = mSessions.lookup(record.identity.ownerKey);
        if (session && session->protocol == 1001 &&
            session->state == SessionState::Authenticated &&
            session->connectionToken == record.identity.connectionToken) {
          record.loadingEndTick =
              mLatestPositionTick.load(std::memory_order_relaxed);
        }
      }
      if (packetId == 8) {
        resourceResponse = true;
        std::string converted;
        accepted =
            mLatestStartGameReady.load(std::memory_order_acquire) &&
            packet_adapters::convertP1001ResourcePackResponseToP2225(
                frame, converted) ==
                packet_adapters::ResourcePackConversionStatus::Converted;
        if (accepted) {
          frame.swap(converted);
        }
      } else if (packetId == 129 || packetId == 135 || packetId == 175) {
        std::string converted;
        if (mLatestStartGameReady.load(std::memory_order_acquire)) {
          chunkStatus = packet_adapters::convertP1001ChunkControlToP2225(
              frame, converted);
        }
        accepted = chunkStatus ==
                   packet_adapters::P2225ChunkConversionStatus::Converted;
        if (accepted) {
          frame.swap(converted);
        } else {
          chunkRejected = true;
          chunkPacketId = packetId;
        }
      } else if (packetId == 19) {
        std::string converted;
        if (mLatestStartGameReady.load(std::memory_order_acquire)) {
          positionStatus =
              packet_adapters::convertP1001MovePlayerFrameToP2225(
                  frame, converted);
        }
        accepted =
            positionStatus ==
            packet_adapters::PlayerMovementConversionStatus::Converted;
        if (accepted) {
          frame.swap(converted);
        } else {
          positionRejected = true;
        }
      } else if (packetId == 44) {
        std::string converted;
        auto status = packet_adapters::convertP1001AnimateFrameToP2225(
            frame, converted);
        accepted =
            mLatestStartGameReady.load(std::memory_order_acquire) &&
            status == packet_adapters::AnimateConversionStatus::Converted;
        if (accepted) {
          frame.swap(converted);
        } else {
          getSelf().getLogger().warn(
              "MagicStar latest_animate stage=ingress_rejected status={} "
              "bytes={}",
              static_cast<int>(status), originalSize);
        }
      } else if (packetId == 141) {
        std::string converted;
        auto status = packet_adapters::convertP1001AnvilDamageFrameToP2225(
            frame, converted);
        accepted =
            mLatestStartGameReady.load(std::memory_order_acquire) &&
            status ==
                packet_adapters::AnvilDamageConversionStatus::Converted;
        if (accepted) {
          frame.swap(converted);
        } else {
          getSelf().getLogger().warn(
              "MagicStar latest_anvil stage=ingress_rejected status={} "
              "bytes={}",
              static_cast<int>(status), originalSize);
        }
      }
    }
  }
  lock.unlock();
  if (!accepted) RejectLatestIngressSelection(captured);
  if (positionRejected) {
    getSelf().getLogger().warn(
        "MagicStar latest_move_player stage=format_rejected phase=c2s "
        "status={} bytes={}",
        static_cast<int>(positionStatus), originalSize);
  }
  if (chunkRejected) {
    getSelf().getLogger().warn(
        "MagicStar latest_chunks stage=control_rejected packet_id={} "
        "status={} bytes={}",
        chunkPacketId, static_cast<int>(chunkStatus), originalSize);
  }
  if (resourceResponse) {
    getSelf().getLogger().info(
        "MagicStar latest_resource_packs stage=response packet_id=8 bytes={} "
        "target_bytes={} status={}",
        originalSize, frame.size(), accepted ? "converted" : "rejected");
  }
  if (!accepted) {
    getSelf().getLogger().warn(
        "MagicStar latest_login stage=frame_rejected sequence={} protocol={}",
        sequence, captured.protocol);
  }
  return accepted ? DataStatus::HasData : DataStatus::BrokenData;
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
    bool usedWorldSession = false;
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
        usedWorldSession = true;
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
      if (staleWorldSelection || !record || (usedWorldSession && !authenticatedLocked(*record))) {
        return DataStatus::NoData;
      }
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
