#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "MagicStar/Native/ItemRegistryAccess.h"
#    include "MagicStar/Native/LegacyPacketObservation.h"
#    include "MagicStar/Native/LoadedBlockAccess.h"
#    include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#    include "MagicStar/PacketAdapters/P2168/P2168Actor.h"
#    include "MagicStar/PacketAdapters/P2168/P2168PlayerRequests.h"
#    include "MagicStar/PacketAdapters/P2168/P2168PlayerSkin.h"
#    include "MagicStar/PacketAdapters/P2193/P2193Gameplay.h"
#    include "MagicStar/PacketAdapters/P2193/P2193Ingress.h"
#    include "MagicStar/PacketAdapters/P2225/P2225ChunkConversion.h"
#    include "MagicStar/PacketAdapters/P2225/P2225MovementRequests.h"
#    include "MagicStar/PacketAdapters/P2225/P2225Roster.h"
#    include "ll/api/mod/NativeMod.h"
#    include "mc/network/MinecraftPacketIds.h"

namespace magicstar {

std::optional<P2193InventoryIngressSelection> MagicStar::SelectP2193InventoryIngress(
    LatestConnectionSelection const& captured, IngressRecord const& record) {
  const auto binding = record.p2193_world.itemBinding();
  const auto& player = record.authenticated_player;
  if (!binding || !player || player->runtime_id != record.p2193_world.startGameRuntimeId()) return std::nullopt;
  const auto& identity = captured.connection_identity;
  if (!mSessions.isAuthenticated(identity.ownerKey, identity.connectionToken, 2193)) return std::nullopt;
  return P2193InventoryIngressSelection{captured, binding, *player, mLatestLevelThread};
}

MagicStar::IngressRecord* MagicStar::FindCurrentP2193InventoryInputLocked(
    P2193InventoryIngressSelection const& snapshot) {
  const auto& selected = snapshot.connection;
  auto* current = FindLatestLoginRecord(selected, LatestLoginState::Forwarded);
  if (!current || !current->p2193_world.spawnForwarded() || current->authenticated_player != snapshot.player ||
      current->p2193_world.itemBinding() != snapshot.item_binding ||
      current->p2193_world.startGameRuntimeId() != snapshot.player.runtime_id) return nullptr;
  const auto& identity = selected.connection_identity;
  if (!mSessions.isAuthenticated(identity.ownerKey, identity.connectionToken, 2193)) return nullptr;
  return current;
}

P2193PreparedInventoryIngress MagicStar::PrepareP2193InventoryIngress(
    P2193InventoryIngressSelection const& snapshot, MinecraftPacketIds id,
    std::string const& frame, std::size_t body_offset,
    packet_adapters::P2193NumericItemResolver resolve_item, packet_adapters::P2168NamedItemResolver resolve_name,
    packet_adapters::InventoryRequestObservation* observation) {
  const auto runtime = snapshot.player.runtime_id;
  const auto& binding = snapshot.item_binding;
  const auto blockAtPlayer = [&](const std::array<std::int32_t, 3>& coordinates)
      -> std::optional<std::uint32_t> {
    // Use the authenticated player's loaded world to recover the
    // native source of any many-to-one display projection.
    if (std::this_thread::get_id() != snapshot.simulation_thread) return std::nullopt;
    {
      std::scoped_lock check(mIngressMutex);
      if (mLatestLevelThread != snapshot.simulation_thread || !FindCurrentP2193InventoryInputLocked(snapshot))
        return std::nullopt;
    }
    return native::ReadLoadedPlayerBlockNetworkId(runtime, coordinates);
  };
  const auto body = std::string_view(frame).substr(body_offset);
  std::string converted;
  using Status = packet_adapters::P2193InventoryStatus;
  Status status;
  if (id == MinecraftPacketIds::PlayerEquipment) {
    status = packet_adapters::ConvertP2193EquipmentBodyToP2225(body, converted, runtime, *binding, resolve_item);
  } else if (id == MinecraftPacketIds::ItemStackRequest) {
    status = packet_adapters::ConvertP2193StackRequestToP2225(body, converted, *binding, resolve_name, observation);
  } else {
    const packet_adapters::P2193InteractionAccess access{*binding, resolve_item, blockAtPlayer, resolve_name};
    status = id == MinecraftPacketIds::InventoryTransaction
        ? packet_adapters::ConvertP2193TransactionToP2225(body, converted, access)
        : packet_adapters::ConvertP2193GameplayInputToP2225(body, converted, access, observation);
  }
  P2193PreparedInventoryIngress prepared{status, {}, {}};
  if (status == Status::Converted) {
    try {
      prepared.frame = frame.substr(0, body_offset);
      prepared.frame.append(converted);
    } catch (...) {
      // The former locked path discarded stale input before assembling its
      // frame. Preserve that ordering for failures while allocating outside.
      prepared.assembly_error = std::current_exception();
    }
  }
  return prepared;
}

NetworkPeer::DataStatus MagicStar::CommitP2193InventoryIngress(
    P2193InventoryIngressSelection const& snapshot, MinecraftPacketIds id,
    P2193PreparedInventoryIngress& prepared, std::string& frame) {
  using DataStatus = NetworkPeer::DataStatus;
  using Status = packet_adapters::P2193InventoryStatus;
  std::unique_lock lock(mIngressMutex);
  auto* current = FindCurrentP2193InventoryInputLocked(snapshot);
  if (!current || prepared.status == Status::Unsupported) return DataStatus::NoData;
  if (prepared.status == Status::Converted) {
    if (prepared.assembly_error) std::rethrow_exception(prepared.assembly_error);
    frame.swap(prepared.frame);
    return DataStatus::HasData;
  }
  // Use the same unique generation that authorized this commit.
  try {
    MarkLatestClosing(*current, snapshot.connection);
  } catch (...) {}
  lock.unlock();
  // A diagnostic failure must not send the completed decision through the generic close path.
  try {
    getSelf().getLogger().info("MagicStar p2193_join stage=ingress_rejected sequence={} packet_id={}",
                               snapshot.connection.sequence, static_cast<std::uint32_t>(id));
  } catch (...) {}
  return DataStatus::BrokenData;
}

NetworkPeer::DataStatus MagicStar::PrepareP2193Ingress(
    IngressRecord& record, LatestConnectionSelection const& captured,
    std::string& frame, std::optional<std::uint32_t> header, std::size_t offset,
    std::unique_lock<std::mutex> lock,
    packet_adapters::InventoryRequestObservation* observation) {
  using DataStatus = NetworkPeer::DataStatus;
  if (record.loginState == LatestLoginState::Closing) return DataStatus::BrokenData;
  if (header && FindLatestLoginRecord(captured, LatestLoginState::Forwarded)) {
    const auto body = std::string_view(frame).substr(offset);
    auto action = record.p2193_resources.receive(*header, body);
    if (action != packet_adapters::P2193ClientAction::Reject) {
      if (action == packet_adapters::P2193ClientAction::ForwardWithoutCache) {
        // This join phase has no validated chunk blob mapping.
        frame[offset] = 0;
      }
      return DataStatus::HasData;
    }
    const auto wire_id = *header & 0x3ffU;
    using Gate = packet_adapters::P2193IngressGate;
    const auto request = packet_adapters::ClassifyP2193IngressRequest(*header);
    const auto discardOptional = [&] {
      lock.unlock();
      static native::LegacyPacketObservation observation;
      observation.note(getSelf(), 2193, wire_id, "request_discarded");
      return DataStatus::NoData;
    };
    if (request.gate == Gate::Discard) {
      if (packet_adapters::IsLegacySourceOnlyRequest(wire_id) ||
          packet_adapters::IsLegacyOptionalRequest(wire_id)) return discardOptional();
      return DataStatus::NoData;
    }
    if (request.gate == Gate::ConnectionControl ||
        request.gate == Gate::PlayerService || request.gate == Gate::Camera) {
      const auto session = mSessions.lookup(record.identity.ownerKey);
      if (!session || session->protocol != 2193 ||
          session->connectionToken != record.identity.connectionToken) return DataStatus::NoData;
      if (request.gate == Gate::ConnectionControl) {
        if (session->state != SessionState::LoginForwarded &&
            session->state != SessionState::Authenticated) return DataStatus::NoData;
        if (wire_id == 5)
          return packet_adapters::ValidateP2193Disconnect(body) ? DataStatus::HasData : DataStatus::NoData;
        packet_adapters::BootstrapControlFrame control;
        // Preserve the native timestamp because the reader applies its own unit conversion.
        return packet_adapters::InspectBootstrapControlFrame(frame, control) ==
                       packet_adapters::BootstrapControlStatus::kValidated
            ? DataStatus::HasData : DataStatus::NoData;
      }
      if (session->state != SessionState::Authenticated) return DataStatus::NoData;
      if (request.gate == Gate::Camera) {
        return record.p2193_world.spawnForwarded() && record.p2193_world.startGameForwarded() && record.p2193_resources.stackConfirmed() &&
                       packet_adapters::ValidateP2193CameraRequest(frame)
                   ? DataStatus::HasData : DataStatus::NoData;
      }
      return record.authenticated_player &&
                     packet_adapters::ValidateP2168PlayerServiceRequest(wire_id, body)
                 ? DataStatus::HasData : DataStatus::NoData;
    }
    if (request.gate == Gate::Policy || request.gate == Gate::SpawnedPolicy) {
      if (!record.p2193_resources.stackConfirmed() ||
          !record.p2193_world.startGameForwarded() || !record.authenticated_player ||
          record.authenticated_player->runtime_id != record.p2193_world.startGameRuntimeId()) return DataStatus::NoData;
      const auto authenticated = [&](const IngressRecord& candidate) {
        const auto session = mSessions.lookup(candidate.identity.ownerKey);
        return session && session->protocol == 2193 && session->state == SessionState::Authenticated &&
               session->connectionToken == candidate.identity.connectionToken;
      };
      if (!authenticated(record)) return DataStatus::NoData;
      if (!record.p2193_world.spawnForwarded() && request.gate == Gate::SpawnedPolicy)
        return DataStatus::NoData;
      if (packet_adapters::IsLegacyOptionalRequest(wire_id)) {
        return packet_adapters::ValidateLegacyOptionalRequest(wire_id, body, record.authenticated_player->runtime_id)
            ? DataStatus::HasData : discardOptional();
      }
      if (wire_id == 74) {
        return packet_adapters::InspectP2193BossEvent(body) == packet_adapters::P2193BossEventKind::Request
            ? DataStatus::HasData : DataStatus::NoData;
      }
      if (wire_id == 351) {
        return packet_adapters::ValidateP2193FurnaceOptions(body) ? DataStatus::HasData : DataStatus::NoData;
      }
      if (packet_adapters::IsP2193EducationRequest(wire_id)) {
        return packet_adapters::ValidateP2193EducationRequest(wire_id, body)
            ? DataStatus::HasData : DataStatus::NoData;
      }
      if (wire_id != 93 && wire_id != 315) {
        return packet_adapters::ValidateP2168PlayerRequest(wire_id, body, record.p2193_world.startGameRuntimeId())
            ? DataStatus::HasData : DataStatus::NoData;
      }
      const auto player = *record.authenticated_player;
      if (wire_id == 93 && (body.size() < 16 ||
          packet_adapters::detail::p2225RosterPackUuid(body.substr(0, 16)) != player.uuid))
        return DataStatus::NoData;
      // Large appearance and diagnostic records can be converted outside the ingress lock.
      lock.unlock();
      std::string converted;
      const bool valid = wire_id == 93
          ? packet_adapters::ConvertP2168PlayerSkinToP2225(body, converted) ==
                packet_adapters::P2168PlayerSkinStatus::kConverted
          : packet_adapters::ConvertP2193DiagnosticsToP2225(body, converted);
      if (!valid) return DataStatus::NoData;
      converted.insert(0, frame, 0, offset);
      lock.lock();
      const auto* current = FindLatestLoginRecord(captured, LatestLoginState::Forwarded);
      if (!current || current->authenticated_player != player || !authenticated(*current))
        return DataStatus::NoData;
      frame.swap(converted);
      return DataStatus::HasData;
    }
    if (request.gate == Gate::EarlyPack &&
        (record.p2193_resources.resourcesOpen() || record.p2193_resources.stackConfirmed())) {
      return packet_adapters::ValidateP2193PackControlRequest(*header, body)
          ? DataStatus::HasData : DataStatus::NoData;
    }
    if ((request.gate == Gate::Play || request.gate == Gate::SpawnedPlay) &&
        record.p2193_world.startGameForwarded() &&
        record.p2193_resources.stackConfirmed()) {
      const auto session = mSessions.lookup(record.identity.ownerKey);
      if (!session || session->protocol != 2193 ||
          session->state != SessionState::Authenticated ||
          session->connectionToken != record.identity.connectionToken) return DataStatus::NoData;
      if (request.gate == Gate::SpawnedPlay && !record.p2193_world.spawnForwarded())
        return DataStatus::NoData;
      return packet_adapters::ValidateP2193PlayRequest(
                 request.play, wire_id, body, record.p2193_world.startGameRuntimeId())
                 ? DataStatus::HasData : DataStatus::NoData;
    }
    if (record.p2193_world.biomesForwarded() && *header <= 0x3ffU) {
      // Player input may race the outbound spawn notification. Never replay it
      // against a later state or turn a dropped action into a failed login.
      if (request.gate == Gate::SpawnedWorld && !record.p2193_world.spawnForwarded())
        return DataStatus::NoData;
      const auto id = static_cast<MinecraftPacketIds>(*header);
      switch (id) {
        case MinecraftPacketIds::SubChunkRequestPacket:
          if (packet_adapters::ValidateSubChunkRequestBody(body)) return DataStatus::HasData;
          break;
        case MinecraftPacketIds::Respawn: {
          const auto respawn = packet_adapters::ReadBootstrapRespawn(body);
          if (respawn && respawn->state == 2 &&
              respawn->player_runtime_id == record.p2193_world.startGameRuntimeId()) return DataStatus::HasData;
          break;
        }
        case MinecraftPacketIds::PlayerAuthInputPacket: {
          using Status = packet_adapters::PlayerMovementInputStatus;
          const auto movement = packet_adapters::inspectP2225PlayerMovementInputBody(body);
          if (movement == Status::Valid) return DataStatus::HasData;
          if (movement == Status::Malformed) break;
        }
        [[fallthrough]];
        case MinecraftPacketIds::InventoryTransaction:
        case MinecraftPacketIds::ItemStackRequest:
        case MinecraftPacketIds::PlayerEquipment: {
          const auto snapshot = SelectP2193InventoryIngress(captured, record);
          if (!snapshot) return DataStatus::NoData;
          lock.unlock();
          auto prepared = PrepareP2193InventoryIngress(
              *snapshot, id, frame, offset,
              native::ResolveNumericItem, native::ResolveNamedItem, observation);
          return CommitP2193InventoryIngress(*snapshot, id, prepared, frame);
        }
        case MinecraftPacketIds::PlayerAction: {
          const auto action = packet_adapters::ReadP2225PlayerActionBody(body);
          if (!action) break;
          if (action->runtime_id != record.p2193_world.startGameRuntimeId() || !action->clientAction())
            return DataStatus::NoData;
          return DataStatus::HasData;
        }
        case MinecraftPacketIds::ClientMovementPredictionSyncPacket:
          if (packet_adapters::ValidateP2225MovementPredictionSyncBody(body))
            return DataStatus::HasData;
          break;
        case MinecraftPacketIds::Animate: {
          std::string converted;
          if (packet_adapters::ConvertP2168AnimateFrameToP2225(frame, converted) !=
              packet_adapters::AnimateConversionStatus::Converted) break;
          std::size_t runtime_offset = 1;
          const auto runtime = packet_adapters::wire::readVarUInt<std::uint64_t>(body, runtime_offset);
          if (runtime != record.p2193_world.startGameRuntimeId()) return DataStatus::NoData;
          frame.swap(converted);
          return DataStatus::HasData;
        }
        case MinecraftPacketIds::Interact:
          return packet_adapters::ValidatePlayerInteract(body, record.p2193_world.startGameRuntimeId())
              ? DataStatus::HasData : DataStatus::NoData;
        case MinecraftPacketIds::RequestChunkRadius:
        case MinecraftPacketIds::SetLocalPlayerAsInit:
        case MinecraftPacketIds::ServerboundLoadingScreenPacket: {
          packet_adapters::BootstrapControlFrame control;
          if (packet_adapters::InspectBootstrapControlFrame(frame, control) !=
              packet_adapters::BootstrapControlStatus::kValidated) break;
          if (id == MinecraftPacketIds::RequestChunkRadius) return DataStatus::HasData;
          if (id == MinecraftPacketIds::SetLocalPlayerAsInit && record.p2193_world.spawnForwarded() &&
              control.player_runtime_id == record.p2193_world.startGameRuntimeId()) return DataStatus::HasData;
          if (id == MinecraftPacketIds::ServerboundLoadingScreenPacket &&
              control.loading_screen_type.value_or(0) > 0) {
            return record.p2193_world.dimension().acceptLoadingScreen(
                *control.loading_screen_type, control.loading_screen_id)
                ? DataStatus::HasData : DataStatus::NoData;
          }
          break;
        }
        case MinecraftPacketIds::Login:
        case MinecraftPacketIds::ClientToServerHandshake:
        case MinecraftPacketIds::ResourcePackClientResponse:
        case MinecraftPacketIds::ResourcePackChunkRequest:
        case MinecraftPacketIds::ClientCacheStatus:
        case MinecraftPacketIds::RequestNetworkSettings:
          break;
        default: {
          if (!record.p2193_world.spawnForwarded()) break;
          const auto session = mSessions.lookup(record.identity.ownerKey);
          if (session && session->state == SessionState::Authenticated &&
              session->protocol == 2193 && session->connectionToken == record.identity.connectionToken) {
            return DataStatus::NoData;
          }
          break;
        }
      }
    }
  }
  lock.unlock();
  RejectLatestIngressSelection(captured);
  getSelf().getLogger().info("MagicStar p2193_join stage=ingress_rejected sequence={} packet_id={}",
                            captured.sequence, header.value_or(0) & 0x3ffU);
  return DataStatus::BrokenData;
}

} // namespace magicstar
#endif
