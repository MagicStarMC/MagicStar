#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD

#include "MagicStar/Native/BroadcastTerrainSource.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/PacketAdapters/P1001BodyPacket.h"
#include "MagicStar/PacketAdapters/p2168_inventory_egress.h"
#include "MagicStar/PacketAdapters/p2168_item_registry.h"
#include "MagicStar/PacketAdapters/p2193_world_egress.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/network/MinecraftPacketIds.h"

#include <memory>
#include <string>

#include <utility>

namespace magicstar {

P2168StartGameSend MagicStar::ReserveP2168StartGame(
    NetworkIdentifier const& source, LatestConnectionSelection const& selected,
    P2168StartGameIdentity player) {
  const auto identity = native::sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(identity, selected);
  if (!record) return P2168StartGameSend::Rejected;

  auto& reserved = record->pending_start_game;
  if (player.runtime_id == 0 ||
      (record->startGameForwarded &&
       (record->startGameRuntimeId != player.runtime_id ||
        record->startGamePlayerUniqueId != player.unique_id)) ||
      (record->authenticated_player && record->authenticated_player->runtime_id != player.runtime_id) ||
      (reserved && (reserved->cancelled || reserved->player != player))) {
    MarkLatestClosing(*record, selected);
    return P2168StartGameSend::Rejected;
  }
  if (reserved) return P2168StartGameSend::Coalesced;
  reserved = P2168StartGameReservation{player};
  return P2168StartGameSend::Reserved;
}

void MagicStar::CompleteP2168StartGame(
    NetworkIdentifier const& source, LatestConnectionSelection const& selected,
    P2168StartGameIdentity player) noexcept {
  try {
    const auto identity = native::sessionIdentity(source);
    std::scoped_lock lock(mIngressMutex);
    auto* exact = mIngressConnections.findExact(selected);
    if (!exact || exact->identity != identity ||
        !exact->pending_start_game || exact->pending_start_game->player != player) return;

    // Release the original reservation even if a second generation now owns
    // the same address. Publication still requires a unique retained peer.
    const auto reserved = std::exchange(exact->pending_start_game, std::nullopt);
    if (reserved->cancelled || !FindP2168RegistrySendRecord(identity, selected)) return;
    exact->startGameForwarded = true;
    exact->startGameRuntimeId = player.runtime_id;
    exact->startGamePlayerUniqueId = player.unique_id;
  } catch (...) {
  }
}

P2168InventoryDelivery MagicStar::PrepareP2168InventoryPacket(
    NetworkIdentifier const& source, Packet const& packet,
    LatestConnectionSelection const& selected, std::uint32_t packet_id,
    std::string&& native, std::string& target) {
    using Delivery = P2168InventoryDelivery;
    using Status = packet_adapters::P2168InventoryStatus;
    if (selected.item_binding) {
      const auto status = packet_adapters::ConvertP2168BoundInventory(
          packet_id, native, target, *selected.item_binding);
      return status == Status::Converted ? Delivery::kImmediate : Delivery::kRejected;
    }
    if (native.empty() || native.size() > packet_adapters::kP2168InventoryBodyBudget)
      return Delivery::kRejected;

    auto status = packet_adapters::ConvertP2168BootstrapInventory(packet_id, native, target);
    auto saved = std::make_unique<packet_adapters::P1001BodyPacket>(packet, std::move(native));
    std::shared_ptr<const packet_adapters::P2168ItemBinding> binding;
    const auto delivery = RouteP2168EarlyInventory(source, selected, status, saved, binding);
    if (delivery != Delivery::kImmediate) return delivery;
    if (binding) {
      status = packet_adapters::ConvertP2168BoundInventory(packet_id, saved->body(), target, *binding);
    }
    return status == Status::Converted ? Delivery::kImmediate : Delivery::kRejected;
}

void MagicStar::SendP2168ItemRegistry(
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId,
    LatestConnectionSelection const& selected,
    native::PacketSend const& origin
) {
    try {
      // A single binding is published for the primary player's connection.
      if (selected.disposition != LatestStartGameDisposition::Convert ||
          recipientSubId != SubClientId::PrimaryClient ||
          packet.mSenderSubId != SubClientId::PrimaryClient) {
        rejectLatestStartGame(source, recipientSubId, selected);
        return;
      }
      BinaryStream stream;
      packet.write(stream);
      packet_adapters::P2168PreparedItemRegistry prepared;
      if (packet_adapters::PrepareP2168ItemRegistry(
              stream.mBuffer, native::Sha256Lowercase, prepared) !=
          packet_adapters::P2168ItemRegistryStatus::Converted) {
        rejectLatestStartGame(source, recipientSubId, selected);
        return;
      }
      packet_adapters::P1001BodyPacket registry_packet(
          packet, std::move(prepared.body));
      const auto binding = std::move(prepared.binding);
      if (!BeginP2168ItemRegistrySend(source, selected) ||
          !IsLatestConnectionCurrent(source, selected)) {
        rejectLatestStartGame(source, recipientSubId, selected);
        return;
      }
      // The native send runs without the ingress lock; publication rechecks
      // this generation.
      origin(source, registry_packet, recipientSubId);
      std::size_t flushed = 0;
      for (;;) {
        P2168InventoryBatch pending;
        if (!CommitP2168ItemRegistrySend(source, selected, binding, pending)) {
          rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        if (pending.empty()) break;
        for (const auto& saved : pending) {
          std::string target;
          const auto status = packet_adapters::ConvertP2168BoundInventory(
              static_cast<std::uint32_t>(saved->getId()), saved->body(), target, *binding);
          if (status != packet_adapters::P2168InventoryStatus::Converted ||
              !IsLatestConnectionCurrent(source, selected)) {
            getSelf().getLogger().warn(
                "MagicStar p2168_join stage=deferred_inventory_rejected sequence={} packet_id={} bytes={} status={}",
                selected.sequence, static_cast<int>(saved->getId()), saved->body().size(), static_cast<int>(status));
            rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          packet_adapters::P1001BodyPacket projected(*saved, std::move(target));
          origin(source, projected, recipientSubId);
          ++flushed;
        }
      }
      if (flushed) {
        getSelf().getLogger().info("MagicStar p2168_join stage=inventory_flushed sequence={} packets={}",
                                          selected.sequence, flushed);
      }
    } catch (...) {
      rejectLatestStartGame(source, recipientSubId, selected);
    }
}

bool MagicStar::BeginP2168ItemRegistrySend(
    NetworkIdentifier const& source,
    LatestConnectionSelection const& expected) {
  const auto identity = native::sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(identity, expected);
  return record && record->p2168_inventory.beginRegistrySend();
}

bool MagicStar::IsP2168BootstrapAnnouncementCurrent(
    NetworkIdentifier const& source,
    LatestConnectionSelection const& expected) {
  const auto identity = native::sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  // Registration and registry publication share the same retained-generation
  // prerequisites; only the announcement additionally requires pre-StartGame.
  const auto* record = FindP2168RegistrySendRecord(identity, expected);
  return record && !record->startGameForwarded;
}

P2168InventoryDelivery MagicStar::RouteP2168EarlyInventory(
    NetworkIdentifier const& source, LatestConnectionSelection const& expected,
    packet_adapters::P2168InventoryStatus bootstrap_status,
    std::unique_ptr<packet_adapters::P1001BodyPacket>& packet,
    std::shared_ptr<const packet_adapters::P2168ItemBinding>& binding) {
  const auto identity = native::sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(identity, expected);
  return record ? record->p2168_inventory.route(bootstrap_status, packet, binding)
                : P2168InventoryDelivery::kRejected;
}

bool MagicStar::CommitP2168ItemRegistrySend(
    NetworkIdentifier const& source, LatestConnectionSelection const& expected,
    std::shared_ptr<const packet_adapters::P2168ItemBinding> const& binding,
    P2168InventoryBatch& pending) {
  if (!binding) return false;
  const auto identity = native::sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(identity, expected);
  return record && record->p2168_inventory.releaseBatchOrPublish(binding, pending);
}

P2193PreparedWorldPacket MagicStar::PrepareP2193WorldPacket(
    LatestConnectionSelection const& expected, Packet const& packet, packet_adapters::P2193WorldRoute route,
    native::BroadcastTerrainReuse terrain) {
  if (expected.protocol != 2193 || expected.disposition != LatestStartGameDisposition::Joining) return {};
  using Disposition = packet_adapters::P2193WorldSendDisposition;
  std::uint64_t runtimeId = 0;
  P2193WorldPublication::Selection selected;
  {
    std::scoped_lock lock(mIngressMutex);
    const auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
    if (!record) return {};
    selected = record->p2193_world.select(
        route, {record->p2193_resources.stackConfirmed(), record->startGameForwarded});
    if (selected.disposition != Disposition::Forward) return {selected.disposition, {}};
    runtimeId = record->startGameRuntimeId;
  }

  using Payload = packet_adapters::P2193WorldPayload;
  if (route.payload != Payload::BlockUpdate && route.payload != Payload::LevelChunk &&
      route.payload != Payload::SubChunk) {
    terrain = {};
  }
  packet_adapters::P2193PreparedWorldPayload projected;
  if (terrain.projected && *terrain.projected) {
    projected.disposition = Disposition::Forward;
  } else {
    constexpr auto target = native::TerrainProjectionTarget::P2193;
    if (auto shared = terrain.source ? terrain.source->Take(target) : std::nullopt) {
      projected = packet_adapters::PrepareP2193TerrainPayload(route, *shared);
    } else {
      BinaryStream stream;
      packet.write(stream);
      if (terrain.source) {
        projected = packet_adapters::PrepareP2193TerrainPayload(route, stream.mBuffer);
        if (projected.disposition == Disposition::Forward)
          terrain.source->Remember(target, std::move(stream.mBuffer));
      } else {
        projected = packet_adapters::PrepareP2193WorldPayload(
            route, std::move(stream.mBuffer),
            {runtimeId, selected.itemBinding.get(), nullptr, native::Sha256Lowercase});
      }
    }
    if (projected.disposition != Disposition::Forward) return {projected.disposition, {}};
    if (terrain.projected) {
      *terrain.projected = std::make_shared<const std::string>(std::move(projected.bytes));
    }
  }
  auto outgoing = terrain.projected
      ? std::make_unique<packet_adapters::P1001BodyPacket>(*terrain.projected, packet)
      : std::make_unique<packet_adapters::P1001BodyPacket>(packet, std::move(projected.bytes));
  const auto publication = CommitP2193WorldPacket(expected, route, selected, projected);
  if (publication != Disposition::Forward) return {publication, {}};
  return {Disposition::Forward, std::move(outgoing)};
}

packet_adapters::P2193WorldSendDisposition MagicStar::CommitP2193WorldPacket(
    LatestConnectionSelection const& expected, packet_adapters::P2193WorldRoute route,
    P2193WorldPublication::Selection const& selected,
    packet_adapters::P2193PreparedWorldPayload& projected) {
  using Disposition = packet_adapters::P2193WorldSendDisposition;
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  if (!record) return Disposition::Reject;
  if (projected.announcedRuntimeId && record->authenticated_player &&
      record->authenticated_player->runtime_id != *projected.announcedRuntimeId) return Disposition::Reject;

  const auto publication = record->p2193_world.commit(
      route, {record->p2193_resources.stackConfirmed(), record->startGameForwarded},
      selected, std::move(projected.itemRegistry));
  if (publication != Disposition::Forward) return publication;
  // Native send may immediately reenter for the next packet on this generation.
  if (projected.announcedRuntimeId) {
    record->startGameRuntimeId = *projected.announcedRuntimeId;
    record->startGameForwarded = true;
  } else if (route.payload == packet_adapters::P2193WorldPayload::Spawn) {
    record->spawnForwarded = true;
  }
  return Disposition::Forward;
}

packet_adapters::P2193WorldSendDisposition MagicStar::ReserveP2193SpawnSend(
    LatestConnectionSelection const& expected) {
  using Disposition = packet_adapters::P2193WorldSendDisposition;
  if (expected.protocol != 2193 || expected.disposition != LatestStartGameDisposition::Joining)
    return Disposition::Reject;
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  if (!record) return Disposition::Reject;
  if (record->p2193_spawn_send_in_flight) return Disposition::Skip;
  record->p2193_spawn_send_in_flight = true;
  return Disposition::Forward;
}

void MagicStar::ReleaseP2193SpawnSend(LatestConnectionSelection const& expected) noexcept {
  try {
    std::scoped_lock lock(mIngressMutex);
    // A colliding connection may make the original record non-unique.
    if (auto* record = mIngressConnections.findExact(expected))
      record->p2193_spawn_send_in_flight = false;
  } catch (...) {}
}

void MagicStar::SendP2193WorldPacket(
    NetworkIdentifier const& source, Packet const& packet, SubClientId recipientSubId,
    LatestConnectionSelection const& selected, packet_adapters::P2193WorldRoute route,
    native::BroadcastTerrainReuse terrain, native::PacketSend const& origin) {
  using Disposition = packet_adapters::P2193WorldSendDisposition;
  if (selected.disposition == LatestStartGameDisposition::Reject) return;
  struct SpawnSendScope {
    MagicStar& plugin;
    LatestConnectionSelection const& selection;
    bool reserved = false;
    ~SpawnSendScope() {
      if (reserved) plugin.ReleaseP2193SpawnSend(selection);
    }
  };
  try {
    SpawnSendScope spawn{*this, selected};
    auto reservation = Disposition::Forward;
    if (route.payload == packet_adapters::P2193WorldPayload::Spawn) {
      reservation = ReserveP2193SpawnSend(selected);
      if (reservation == Disposition::Skip) return;
      spawn.reserved = reservation == Disposition::Forward;
    }

    if (reservation == Disposition::Forward) {
      auto prepared = PrepareP2193WorldPacket(selected, packet, route, terrain);
      if (prepared.disposition == Disposition::Skip) return;
      if (prepared.packet && IsLatestConnectionCurrent(source, selected)) {
        origin(source, *prepared.packet, recipientSubId);
        const auto id = static_cast<MinecraftPacketIds>(route.wireId);
        if (id == MinecraftPacketIds::JigsawStructureDataPacket || id == MinecraftPacketIds::VoxelShapesPacket ||
            id == MinecraftPacketIds::StartGame || id == MinecraftPacketIds::BiomeDefinitionList ||
            id == MinecraftPacketIds::AvailableActorIDList || id == MinecraftPacketIds::PlayStatus) {
          getSelf().getLogger().info("MagicStar p2193_join stage=sent sequence={} packet_id={}",
                                    selected.sequence, static_cast<int>(id));
        }
        return;
      }
    }
    getSelf().getLogger().info("MagicStar p2193_join stage=egress_rejected sequence={} packet_id={}",
                              selected.sequence, static_cast<int>(route.wireId));
  } catch (...) {}
  rejectLatestStartGame(source, recipientSubId, selected);
}

} // namespace magicstar

#endif
