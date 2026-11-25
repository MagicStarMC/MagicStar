#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD

#include "MagicStar/Native/BroadcastTerrainSource.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/PacketAdapters/InventoryFeedbackObservation.h"
#include "MagicStar/PacketAdapters/P1001BodyPacket.h"
#include "MagicStar/PacketAdapters/P2225StartGameToP1001.h"
#include "MagicStar/PacketAdapters/PacketWire.h"
#include "MagicStar/PacketAdapters/p2168_inventory_egress.h"
#include "MagicStar/PacketAdapters/p2168_item_registry.h"
#include "MagicStar/PacketAdapters/p2168_start_game.h"
#include "MagicStar/PacketAdapters/p2193_world_egress.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/packet/StartGamePacket.h"
#include "mc/world/level/block/definition/ServerBlockProperty.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace magicstar {
namespace {

std::optional<std::uint64_t> ReadMatchingStartGameRuntime(
    std::string_view body, std::uint64_t nativeRuntimeId) {
  std::size_t offset = 0;
  const auto entityId = packet_adapters::wire::readVarUInt<std::uint64_t>(body, offset);
  const auto runtimeId = packet_adapters::wire::readVarUInt<std::uint64_t>(body, offset);
  if (!entityId || !runtimeId || *runtimeId != nativeRuntimeId) return std::nullopt;
  return runtimeId;
}

std::optional<P2168StartGameIdentity> PrepareP2168StartGame(
    StartGamePacket const& packet, std::string& target) {
  BinaryStream stream;
  packet.write(stream);
  packet_adapters::P2225StartGameSourceMetadata metadata;
  const auto status = packet_adapters::ConvertP2225StartGameToP2168Vanilla(
      stream.mBuffer, target, metadata, native::Sha256Lowercase);
  // The converted registry fields can differ from the native packet's fields.
  if (status != packet_adapters::StartGameConversionStatus::Converted ||
      metadata.checksum != static_cast<std::uint64_t>(packet.mServerBlockTypeRegistryChecksum) ||
      metadata.block_properties != packet.mBlockProperties.get().size() ||
      metadata.hashes != static_cast<bool>(packet.mBlockNetworkIdsAreHashes) ||
      metadata.client_generation != static_cast<bool>(packet.mServerEnabledClientSideGeneration)) {
    return std::nullopt;
  }
  const auto runtimeId = ReadMatchingStartGameRuntime(target, packet.mRuntimeId.get().rawID);
  if (!runtimeId) return std::nullopt;
  return P2168StartGameIdentity{*runtimeId, packet.mEntityId.get().rawID};
}

} // namespace

void MagicStar::SendP2168StartGame(
    NetworkIdentifier const& source, Packet const& packet, SubClientId recipientSubId,
    LatestConnectionSelection const& selected, native::PacketSend const& origin) {
  if (recipientSubId != SubClientId::PrimaryClient ||
      packet.mSenderSubId != SubClientId::PrimaryClient) return;

  try {
    if (selected.disposition == LatestStartGameDisposition::Convert) {
      std::string target;
      const auto player = PrepareP2168StartGame(static_cast<StartGamePacket const&>(packet), target);
      if (player) {
        const packet_adapters::P1001BodyPacket converted(packet, std::move(target));
        if (IsLatestConnectionCurrent(source, selected)) {
          switch (ReserveP2168StartGame(source, selected, *player)) {
            case P2168StartGameSend::Reserved:
              origin(source, converted, recipientSubId);
              CompleteP2168StartGame(source, selected, *player);
              break;
            case P2168StartGameSend::Rejected:
              rejectLatestStartGame(source, recipientSubId, selected);
              break;
            case P2168StartGameSend::Coalesced:
              break;
          }
          return;
        }
      }
    }
    getSelf().getLogger().warn(
        "MagicStar p2168_join stage=outbound_rejected sequence={} packet_id={}",
        selected.sequence, static_cast<int>(MinecraftPacketIds::StartGame));
  } catch (...) {
  }
  rejectLatestStartGame(source, recipientSubId, selected);
}

void MagicStar::SendP1001StartGame(
    NetworkIdentifier const& source, Packet const& packet, SubClientId recipientSubId,
    LatestConnectionSelection const& selected, native::PacketSend const& origin) {
  using Status = packet_adapters::StartGameConversionStatus;
  std::optional<packet_adapters::P1001BodyPacket> converted;
  std::uint64_t forwardedRuntimeId = 0;
  try {
    if (selected.disposition == LatestStartGameDisposition::Convert) {
      BinaryStream stream;
      packet.write(stream);
      std::string target;
      packet_adapters::P2225StartGameRegistryFields registry;
      auto status = packet_adapters::convertP2225StartGameToP1001(stream.mBuffer, target, registry);
      if (status == Status::Converted) {
        const auto& startGame = static_cast<StartGamePacket const&>(packet);
        if (registry.checksum == static_cast<std::uint64_t>(startGame.mServerBlockTypeRegistryChecksum) &&
            registry.blockProperties == startGame.mBlockProperties.get().size() &&
            registry.hashes == static_cast<bool>(startGame.mBlockNetworkIdsAreHashes)) {
          forwardedRuntimeId = ReadMatchingStartGameRuntime(target, startGame.mRuntimeId.get().rawID).value_or(0);
          observeLatestBlockDefinitions(source, selected, startGame);
          getSelf().getLogger().info(
              "MagicStar latest_block_registry stage=start_game_fields_verified checksum={} block_properties={} hashes={}",
              registry.checksum, registry.blockProperties, registry.hashes);
          converted.emplace(packet, std::move(target));
        } else {
          status = Status::InvalidCanonicalBody;
        }
      }
      if (status != Status::Converted) {
        getSelf().getLogger().warn(
            "MagicStar latest_start_game stage=conversion_rejected packet_id={} status={} bytes={}",
            static_cast<int>(MinecraftPacketIds::StartGame), static_cast<int>(status), stream.mBuffer.size());
      }
    }
    if (converted && !IsLatestConnectionCurrent(source, selected)) converted.reset();
  } catch (...) {
    converted.reset();
  }
  if (!converted) {
    rejectLatestStartGame(source, recipientSubId, selected);
    return;
  }
  origin(source, *converted, recipientSubId);
  markLatestStartGameForwarded(source, selected, forwardedRuntimeId, recipientSubId);
  getSelf().getLogger().info("MagicStar latest_start_game stage=forwarded packet_id={}",
                            static_cast<int>(MinecraftPacketIds::StartGame));
}

void MagicStar::markLatestStartGameForwarded(
    NetworkIdentifier const& source, LatestConnectionSelection const& expected,
    std::uint64_t runtimeId, SubClientId recipientSubId) noexcept {
  if (!expected.peer || runtimeId == 0 ||
      recipientSubId != SubClientId::PrimaryClient) {
    return;
  }
  try {
    auto identity = native::sessionIdentity(source);
    std::scoped_lock lock(mIngressMutex);
    auto* bound = mIngressConnections.findExact(expected);
    if (!bound || bound->loginState != LatestLoginState::Forwarded || bound->identity != identity ||
        mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active ||
        !IsLatestWorldProtocolReady(bound->protocol)) return;
    auto& record = *bound;
    record.startGameForwarded = true;
    if (record.startGameRuntimeId == 0) {
      record.startGameRuntimeId = runtimeId;
    }
  } catch (...) {
  }
}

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
          ObserveInventoryUpdate(selected, saved->getId(), projected.body());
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
        if (id == MinecraftPacketIds::ItemStackResponse && InventoryObservationEnabled()) {
          if (const auto responses = packet_adapters::ReadInventoryResponseObservation(prepared.packet->body()))
            ObserveInventoryResponses(selected, *responses);
        }
        ObserveInventoryUpdate(selected, id, prepared.packet->body());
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
