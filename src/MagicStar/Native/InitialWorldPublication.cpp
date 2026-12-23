#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD

#include "MagicStar/PacketAdapters/P120/P649Terrain.h"
#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/Native/BroadcastTerrainSource.h"
#include "MagicStar/Native/DiagnosticEnvironment.h"
#include "MagicStar/Native/MixedBlockSubmission.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/Native/PacketEgress.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/PacketAdapters/Common/InventoryFeedbackObservation.h"
#include "MagicStar/PacketAdapters/P1001/P1001BodyPacket.h"
#include "MagicStar/PacketAdapters/P2225/P2225StartGameToP1001.h"
#include "MagicStar/PacketAdapters/P2168/P2168StartGame.h"
#include "MagicStar/PacketAdapters/P2193/P2193WorldEgress.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/packet/AddActorPacket.h"
#include "mc/network/packet/RemoveActorPacket.h"
#include "mc/network/packet/SetActorDataPacket.h"
#include "mc/network/packet/StartGamePacket.h"
#include "mc/world/actor/DataItem2.h"
#include "mc/world/level/block/definition/ServerBlockProperty.h"

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace magicstar {
namespace {

bool ShouldObserveP2193AddActorRejection(packet_adapters::P2193WorldRoute route) noexcept {
  if (route.wireId != static_cast<std::uint32_t>(MinecraftPacketIds::AddActor) ||
      route.payload != packet_adapters::P2193WorldPayload::AddActor) return false;
  static const bool enabled = native::DiagnosticRequested("MAGICSTAR_P2193_ACTOR_REJECTION");
  return enabled;
}

struct P2193AddActorRejection {
  static constexpr std::size_t kBodyLimit = 4096;
  MagicStar* plugin;
  std::uint64_t sequence;
  const char* stage = "selection";
  std::optional<std::size_t> sourceBytes = std::nullopt;
  std::optional<std::string> body = std::nullopt;
  bool projectionRejected = false;

  void capture(std::string_view source) noexcept {
    if (!plugin) return;
    sourceBytes = source.size();
    if (source.size() > kBodyLimit) return;
    try {
      body.emplace(source);
    } catch (...) {}
  }

  ~P2193AddActorRejection() noexcept {
    if (!plugin || !stage) return;
    static std::atomic<unsigned> attempts{0};
    constexpr unsigned kLimit = 4;
    if (attempts.load(std::memory_order_relaxed) >= kLimit ||
        attempts.fetch_add(1, std::memory_order_relaxed) >= kLimit) return;

    int conversionStatus = -1;
    if (projectionRejected && body) {
      try {
        std::string target;
        conversionStatus = static_cast<int>(packet_adapters::ConvertP2225AddActorToP2193(*body, target));
      } catch (...) {}
    }
    try {
      std::string hex = sourceBytes && *sourceBytes > kBodyLimit ? "omitted_large" : "unavailable";
      if (body) {
        constexpr std::string_view digits = "0123456789abcdef";
        hex.clear();
        hex.reserve(body->size() * 2);
        for (const unsigned char byte : *body) {
          hex.push_back(digits[byte >> 4]);
          hex.push_back(digits[byte & 15]);
        }
      }
      plugin->getSelf().getLogger().info(
          "MagicStar p2193_actor_rejection stage={} sequence={} packet_id=13 source_bytes={} "
          "conversion_status={} body_hex={}",
          stage, sequence, sourceBytes ? std::to_string(*sourceBytes) : "-", conversionStatus, hex);
    } catch (...) {}
  }
};

std::optional<std::uint64_t> P2193DisplayBlockActor(SetActorDataPacket const& packet) {
  for (const auto& item : *packet.mPackedItems) {
    const auto* data = item.get();
    if (!data || data->getId() != static_cast<DataItem::ID>(ActorDataIDs::DisplayTileRuntimeId)) continue;
    const auto value = data->getData<int>();
    if (value && *value != 0) return packet.mId.get().rawID;
  }
  return std::nullopt;
}

bool MatchesStartGameIdentity(std::string_view body, StartGamePacket const& packet) {
  packet_adapters::detail::StartGameCursor cursor(body);
  const auto uniqueId = cursor.signed64();
  const auto runtimeId = cursor.var64();
  return cursor.valid() && uniqueId == packet.mEntityId.get().rawID &&
      runtimeId == packet.mRuntimeId.get().rawID;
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
      metadata.client_generation != static_cast<bool>(packet.mServerEnabledClientSideGeneration) ||
      !MatchesStartGameIdentity(target, packet)) {
    return std::nullopt;
  }
  return P2168StartGameIdentity{packet.mRuntimeId.get().rawID, packet.mEntityId.get().rawID};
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
          P2168StartGameReservation attempt{*player};
          switch (ReserveP2168StartGame(source, selected, attempt)) {
            case P2168StartGameSend::Reserved:
              CompleteP2168StartGame(source, selected, attempt, InvokeStartGame(
                  [&] { return origin.sendCurrent(*this, source, converted, recipientSubId, selected); },
                  [&] { return origin.matchesRecipient(*this, source, converted, recipientSubId, selected); }));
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
  P2168StartGameIdentity forwardedPlayer{};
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
            registry.hashes == static_cast<bool>(startGame.mBlockNetworkIdsAreHashes) &&
            MatchesStartGameIdentity(target, startGame)) {
          forwardedPlayer = {startGame.mRuntimeId.get().rawID, startGame.mEntityId.get().rawID};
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
  if (!origin.sendCurrent(*this, source, *converted, recipientSubId, selected) ||
      !origin.matchesRecipient(*this, source, *converted, recipientSubId, selected)) return;
  markLatestStartGameForwarded(source, selected, forwardedPlayer, recipientSubId);
  getSelf().getLogger().info("MagicStar latest_start_game stage=forwarded packet_id={}",
                            static_cast<int>(MinecraftPacketIds::StartGame));
}

void MagicStar::markLatestStartGameForwarded(
    NetworkIdentifier const& source, LatestConnectionSelection const& expected,
    P2168StartGameIdentity player, SubClientId recipientSubId) noexcept {
  if (!expected.peer || player.runtime_id == 0 ||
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
      record.startGameRuntimeId = player.runtime_id;
      record.startGamePlayerUniqueId = player.unique_id;
    }
  } catch (...) {
  }
}

P2168StartGameSend MagicStar::ReserveP2168StartGame(
    NetworkIdentifier const& source, LatestConnectionSelection const& selected,
    P2168StartGameReservation& attempt) {
  const auto identity = native::sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLegacyWorldRecord(identity, selected);
  if (!record) return P2168StartGameSend::Rejected;

  const auto status = ReserveStartGame(*record, attempt);
  if (status == P2168StartGameSend::Rejected) MarkLatestClosing(*record, selected);
  return status;
}

void MagicStar::CompleteP2168StartGame(
    NetworkIdentifier const& source, LatestConnectionSelection const& selected,
    P2168StartGameReservation const& attempt, StartGameDelivery delivery,
    P120Publication publication) noexcept {
  if (delivery == StartGameDelivery::Confirmed) {
    try {
      if (!native::matchesSessionIdentity(source, selected.connection_identity)) delivery = StartGameDelivery::Failed;
    } catch (...) {
      delivery = StartGameDelivery::Failed;
    }
  }
  try {
    std::scoped_lock lock(mIngressMutex);
    auto* exact = mIngressConnections.findExact(selected);
    const auto* p622 = std::get_if<P120EarlyStartGamePublication>(&publication);
    const auto* p630 = std::get_if<P630ServerGeneratedHashPublication>(&publication);
    const auto* p649 = std::get_if<P649StartGamePublication>(&publication);
    const auto* p662 = std::get_if<P662ServerGeneratedHashPublication>(&publication);
    const auto* p671 = std::get_if<P671ServerGeneratedHashPublication>(&publication);
    const auto validPublication = [&] {
      if (!exact) return false;
      switch (selected.protocol) {
      case 622:
        return p622 && p622->profile == P120EarlyStartGamePublication::Profile::P622HashedPair &&
            p622->p622Catalogue && !p622->p618Catalogue && exact->p622ResourcePacks.stackConfirmed() &&
            (!exact->p622Catalogue || exact->p622Catalogue == p622->p622Catalogue) &&
            FindP618Or622PackRecordLocked(selected) == exact;
      case 630:
        return p630 && p630->catalogue && exact->p630ResourcePacks.stackConfirmed() &&
            (!exact->p630Catalogue || exact->p630Catalogue == p630->catalogue) &&
            FindP630PackRecordLocked(selected) == exact;
      case 649:
        return p649 && p649->catalogue && exact->p649ResourcePacks.stackConfirmed() &&
            p649->mode == packet_adapters::P649TerrainNetworkIds::PaletteOrdinals &&
            (!exact->p649TerrainMode || exact->p649TerrainMode == p649->mode) &&
            (!exact->p649Catalogue || exact->p649Catalogue == p649->catalogue) &&
            FindP649PackRecordLocked(selected) == exact;
      case 662:
        return p662 && p662->catalogue && exact->p662ResourcePacks.stackConfirmed() &&
            (!exact->p662Catalogue || exact->p662Catalogue == p662->catalogue) &&
            FindP662PackRecordLocked(selected) == exact;
      case 671:
        return p671 && p671->inventory && exact->p671ResourcePacks.stackConfirmed() &&
            FindP671PackRecordLocked(selected) == exact;
      default: return std::holds_alternative<std::monostate>(publication);
      }
    };
    if (delivery == StartGameDelivery::Confirmed && !validPublication()) delivery = StartGameDelivery::Failed;
    const bool publish = P120ReadinessBit(selected.protocol) && exact && exact->pending_start_game &&
        exact->pending_start_game->ticket == attempt.ticket && exact->pending_start_game->player == attempt.player &&
        !exact->pending_start_game->cancelled && delivery == StartGameDelivery::Confirmed;
    FinishStartGame(mIngressConnections, selected, attempt, delivery,
        [&] { return FindLegacyWorldRecord(selected.connection_identity, selected); },
        [&](IngressRecord& record) { MarkLatestClosing(record, selected); });
    if (!publish || !exact->startGameForwarded || exact->startGameFailed) return;
    if (p622) {
      exact->p622Catalogue = p622->p622Catalogue;
      exact->p618Or622HashedStartGamePairSubmitted = true;
      if (p622->readOnlyOverworldPreview) exact->p120ShortReadOnlyTerrain.arm();
    } else if (p630) {
      exact->p630Catalogue = p630->catalogue;
      exact->p630HashedStartGamePair = true;
      if (p630->readOnlyOverworldPreview) exact->p120ShortReadOnlyTerrain.arm();
    } else if (p649) {
      exact->p649TerrainMode = p649->mode;
      exact->p649Catalogue = p649->catalogue;
      if (p649->readOnlyOverworldPreview) exact->p649ReadOnlyTerrain.arm();
    } else if (p662) {
      exact->p662Catalogue = p662->catalogue;
      if (p662->readOnlyOverworldPreview) exact->p662ReadOnlyTerrain.arm();
    } else if (p671) {
      exact->p671InventoryDisplay = p671->inventory;
      exact->p671ServerGeneratedHashesSubmitted = true;
      exact->p671LeafPreview = p671->readOnlyOverworldLeaf;
      exact->p671PlantPreview = p671->readOnlyOverworldPlants;
      exact->p671PrimaryHeightPreview = p671->keepOverworldPrimaryHeight;
      exact->p671ExplicitRenderPrimaryPreview = p671->keepOverworldPrimaryWithExplicitRender;
      exact->p671ExactWaterOverlayPreview = p671->allowOverworldExactWaterOverlay;
      if (exact->p671LeafPreview || exact->p671PlantPreview || exact->p671ExplicitRenderPrimaryPreview ||
          exact->p671ExactWaterOverlayPreview) exact->p671ReadOnlyTerrain.arm();
    }
  } catch (...) {
  }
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

P2193PreparedWorldPacket MagicStar::PrepareP2193WorldPacket(
    LatestConnectionSelection const& expected, Packet const& packet, packet_adapters::P2193WorldRoute route,
    native::BroadcastTerrainReuse terrain) {
  P2193AddActorRejection rejected{
      ShouldObserveP2193AddActorRejection(route) ? this : nullptr, expected.sequence};
  if (expected.protocol != 2193 || expected.disposition != LatestStartGameDisposition::Joining) return {};
  using Disposition = packet_adapters::P2193WorldSendDisposition;
  using Payload = packet_adapters::P2193WorldPayload;
  const auto displayBlockActor = route.payload == Payload::ActorData
      ? P2193DisplayBlockActor(static_cast<const SetActorDataPacket&>(packet))
      : std::nullopt;
  std::uint64_t runtimeId = 0;
  P2193WorldPublication::Selection selected;
  bool initialInventory = false;
  rejected.stage = "record";
  {
    std::scoped_lock lock(mIngressMutex);
    const auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
    if (!record) return {};
    rejected.stage = "publication";
    const auto* world = record->p2193_world.outbound();
    if (!world) return {};
    const bool confirmed = record->p2193_resources.stackConfirmed();
    selected = world->select(route, confirmed, displayBlockActor);
    initialInventory = !record->p2193_inventory.ready() && world->allowsEarlyInventory(route, confirmed);
    if (!initialInventory && selected.disposition != Disposition::Forward) {
      if (selected.disposition == Disposition::Skip) rejected.stage = nullptr;
      return {selected.disposition, {}};
    }
    runtimeId = world->startGameRuntimeId();
  }

  rejected.stage = "project";
  if (route.payload != Payload::BlockUpdate && route.payload != Payload::LevelChunk &&
      route.payload != Payload::SubChunk) {
    terrain = {};
  }
  packet_adapters::P2193PreparedWorldPayload projected;
  auto sharedProjection = terrain.CachedProjection();
  if (sharedProjection) {
    projected.disposition = Disposition::Forward;
  } else {
    if (terrain.HasSharedSource()) {
      std::optional<BinaryStream> stream;
      terrain.ProjectSource([&]() -> std::string& {
        stream.emplace();
        packet.write(*stream);
        return stream->mBuffer;
      }, [&](std::string_view body) {
        projected = packet_adapters::PrepareP2193TerrainPayload(route, body);
        return projected.disposition == Disposition::Forward;
      });
    } else {
      BinaryStream stream;
      packet.write(stream);
      rejected.capture(stream.mBuffer);
      if (initialInventory) {
        // A remote actor may disappear before its AddPlayer can be sent. Only
        // the local player has a stable runtime ID at this point.
        if ((route.wireId == 31 || route.wireId == 32) && !selected.itemBinding) {
          std::size_t offset = 0;
          if (packet_adapters::wire::readVarUInt<std::uint64_t>(stream.mBuffer, offset) != runtimeId)
            return {Disposition::Skip, {}};
        }
        const auto status = packet_adapters::InspectP2193InitialInventory(route, stream.mBuffer);
        if (route.payload == Payload::StackResponse && status == packet_adapters::P2193InventoryStatus::Unsupported)
          return {Disposition::Skip, {}};
        auto saved = std::make_unique<packet_adapters::P1001BodyPacket>(packet, std::move(stream.mBuffer));
        P2193InventoryState::BindingPtr binding;
        {
          std::scoped_lock lock(mIngressMutex);
          auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
          const auto* world = record ? record->p2193_world.outbound() : nullptr;
          if (!world || !record->p2193_resources.stackConfirmed() || world->startGameRuntimeId() != runtimeId)
            return {Disposition::Skip, {}};
          const auto delivery = record->p2193_inventory.route(status, saved, binding);
          if (delivery == P2168InventoryDelivery::kDeferred) return {Disposition::Skip, {}};
          if (delivery != P2168InventoryDelivery::kImmediate || binding != world->itemBinding()) return {};
          selected = world->select(route, true);
        }
        stream.mBuffer.assign(saved->body());
      }
      projected = packet_adapters::PrepareP2193WorldPayload(
          route, std::move(stream.mBuffer),
          {runtimeId, selected.itemBinding.get(), nullptr, native::Sha256Lowercase,
           selected.minecart ? &selected.minecart->display : nullptr});
    }
    if (projected.disposition != Disposition::Forward) {
      if (projected.disposition == Disposition::Skip) rejected.stage = nullptr;
      rejected.projectionRejected = projected.disposition == Disposition::Reject;
      return {projected.disposition, {}};
    }
    if (route.payload == Payload::StartGame &&
        !MatchesStartGameIdentity(projected.bytes, static_cast<StartGamePacket const&>(packet))) return {};
    sharedProjection = terrain.ShareProjection(projected.bytes);
  }
  auto outgoing = sharedProjection
      ? std::make_unique<packet_adapters::P1001BodyPacket>(std::move(sharedProjection), packet)
      : std::make_unique<packet_adapters::P1001BodyPacket>(packet, std::move(projected.bytes));
  rejected.stage = nullptr;
  return {Disposition::Forward, std::move(outgoing), std::move(selected), std::move(projected)};
}

packet_adapters::P2193WorldSendDisposition MagicStar::CommitP2193WorldPacket(
    LatestConnectionSelection const& expected, packet_adapters::P2193WorldRoute route,
    Packet const& packet, P2193PreparedWorldPacket& prepared, P2193WorldPublication::Draft& root) {
  using Disposition = packet_adapters::P2193WorldSendDisposition;
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  if (!record) return Disposition::Reject;
  auto& projected = prepared.projected;
  if (projected.announcedRuntimeId && record->authenticated_player &&
      record->authenticated_player->runtime_id != *projected.announcedRuntimeId) return Disposition::Reject;

  auto* world = record->p2193_world.stage(route, root);
  if (!world) return Disposition::Reject;
  const auto disposition = world->commit(
      route, record->p2193_resources.stackConfirmed(), prepared.selection, projected);
  if (disposition != Disposition::Forward) return disposition;
  if (route.payload == packet_adapters::P2193WorldPayload::ItemRegistry &&
      !record->p2193_inventory.beginRegistrySend()) return Disposition::Reject;
  const auto id = static_cast<MinecraftPacketIds>(route.wireId);
  auto& minecarts = world->minecarts();
  if (id == MinecraftPacketIds::AddActor) {
    const auto& actor = static_cast<const AddActorPacket&>(packet);
    // A native send can reenter with SetActorData for the actor being announced.
    minecarts.publish(actor.mEntityId.get().rawID, actor.mRuntimeId.get().rawID, actor.mActorType.get());
  } else if (id == MinecraftPacketIds::RemoveActor) {
    const auto& actor = static_cast<const RemoveActorPacket&>(packet);
    minecarts.remove(actor.mEntityId.get().rawID);
  }
  return Disposition::Forward;
}

bool MagicStar::FlushP2193Inventory(
    NetworkIdentifier const& source, SubClientId subId, LatestConnectionSelection const& selected,
    native::PacketSend const& origin) {
  using Disposition = packet_adapters::P2193WorldSendDisposition;
  for (;;) {
    P2193InventoryState::RegistrySendStep step;
    P2193InventoryState::BindingPtr binding;
    std::uint64_t runtimeId = 0;
    {
      std::scoped_lock lock(mIngressMutex);
      auto* record = FindLatestLoginRecord(selected, LatestLoginState::Forwarded);
      const auto* world = record ? record->p2193_world.outbound() : nullptr;
      if (!world || !record->p2193_resources.stackConfirmed() || !world->itemBinding()) return false;
      binding = world->itemBinding();
      runtimeId = world->startGameRuntimeId();
      step = record->p2193_inventory.advanceRegistrySend(binding);
    }
    if (std::holds_alternative<P2193InventoryState::Published>(step)) return true;
    const auto* batch = std::get_if<P2193InventoryState::Batch>(&step);
    if (!batch) return false;
    for (const auto& saved : *batch) {
      const auto id = saved->getId();
      const auto route = packet_adapters::DescribeP2193WorldPacket(static_cast<std::uint32_t>(id));
      auto projected = packet_adapters::PrepareP2193WorldPayload(
          route, std::string(saved->body()), {runtimeId, binding.get()});
      if (projected.disposition == Disposition::Skip) continue;
      if (projected.disposition != Disposition::Forward || !IsLatestConnectionCurrent(source, selected))
        return false;
      packet_adapters::P1001BodyPacket outgoing(*saved, std::move(projected.bytes));
      if (!origin.sendCurrent(*this, source, outgoing, subId, selected)) return false;
      if (id == MinecraftPacketIds::ItemStackResponse && InventoryObservationEnabled()) {
        if (const auto responses = packet_adapters::ReadInventoryResponseObservation(outgoing.body()))
          ObserveInventoryResponses(selected, *responses);
      }
      ObserveInventoryUpdate(selected, id, outgoing.body());
    }
  }
}

packet_adapters::P2193WorldSendDisposition MagicStar::ReserveP2193SpawnSend(
    LatestConnectionSelection const& expected) {
  using Disposition = packet_adapters::P2193WorldSendDisposition;
  if (expected.protocol != 2193 || expected.disposition != LatestStartGameDisposition::Joining)
    return Disposition::Reject;
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  if (!record) return Disposition::Reject;
  return record->p2193_world.reserveSpawnSend();
}

void MagicStar::ReleaseP2193SpawnSend(LatestConnectionSelection const& expected) noexcept {
  try {
    std::scoped_lock lock(mIngressMutex);
    // A colliding connection may make the original record non-unique.
    if (auto* record = mIngressConnections.findExact(expected))
      record->p2193_world.releaseSpawnSend();
  } catch (...) {}
}

void MagicStar::SendP2193WorldPacket(
    NetworkIdentifier const& source, Packet const& packet, SubClientId recipientSubId,
    LatestConnectionSelection const& selected, packet_adapters::P2193WorldRoute route,
    native::BroadcastTerrainReuse terrain, native::PacketSend const& origin) {
  using Disposition = packet_adapters::P2193WorldSendDisposition;
  if (selected.disposition == LatestStartGameDisposition::Reject) {
    P2193AddActorRejection rejected{
        ShouldObserveP2193AddActorRejection(route) ? this : nullptr, selected.sequence};
    return;
  }
  struct WorldSendScope {
    MagicStar& plugin;
    LatestConnectionSelection const& selection;
    P2193WorldPublication::Draft root{};
    bool reserved = false;
    ~WorldSendScope() {
      if (root) {
        std::scoped_lock lock(plugin.mIngressMutex);
        if (auto* record = plugin.mIngressConnections.findExact(selection);
            record && record->p2193_world.discard(root) && !record->p2193_world.itemBinding()) {
          // A nested inventory update may refer to an aborted StartGame or
          // directory. Never replay it on a later attempt, even on this peer.
          record->p2193_inventory = {};
        }
      }
      if (reserved) plugin.ReleaseP2193SpawnSend(selection);
    }
  };
  try {
    WorldSendScope send{*this, selected};
    auto reservation = Disposition::Forward;
    if (route.payload == packet_adapters::P2193WorldPayload::Spawn) {
      reservation = ReserveP2193SpawnSend(selected);
      if (reservation == Disposition::Skip) return;
      send.reserved = reservation == Disposition::Forward;
    }

    if (reservation == Disposition::Forward) {
      auto prepared = PrepareP2193WorldPacket(selected, packet, route, terrain);
      if (prepared.disposition == Disposition::Skip) return;
      if (prepared.packet && IsLatestConnectionCurrent(source, selected)) {
        const auto id = static_cast<MinecraftPacketIds>(route.wireId);
        if (!origin.matchesRecipient(*this, source, *prepared.packet, recipientSubId, selected)) return;
        // Spawn has no dependent outbound prerequisite. Keep inbound gameplay gated
        // until the writer returns, while the reservation coalesces nested Spawn.
        if (send.reserved) {
          origin(source, *prepared.packet, recipientSubId);
          if (!IsLatestConnectionCurrent(source, selected) ||
              !origin.matchesRecipient(*this, source, *prepared.packet, recipientSubId, selected)) return;
        }
        const auto publication = CommitP2193WorldPacket(selected, route, packet, prepared, send.root);
        if (publication == Disposition::Skip) return;
        if (publication == Disposition::Reject) {
          P2193AddActorRejection rejected{
              ShouldObserveP2193AddActorRejection(route) ? this : nullptr, selected.sequence, "commit"};
          rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        if (!send.reserved) origin(source, *prepared.packet, recipientSubId);
        if (route.payload == packet_adapters::P2193WorldPayload::ItemRegistry) {
          if (!IsLatestConnectionCurrent(source, selected) ||
              !origin.matchesRecipient(*this, source, *prepared.packet, recipientSubId, selected)) return;
          if (!FlushP2193Inventory(source, recipientSubId, selected, origin)) {
            RejectLatestIngressSelection(selected);
            return;
          }
        }
        if (send.root) {
          if (!IsLatestConnectionCurrent(source, selected) ||
              !origin.matchesRecipient(*this, source, *prepared.packet, recipientSubId, selected)) return;
          std::scoped_lock lock(mIngressMutex);
          auto* record = FindLatestLoginRecord(selected, LatestLoginState::Forwarded);
          if (!record) return;
          if (!record->p2193_resources.stackConfirmed() ||
              (record->authenticated_player &&
               record->authenticated_player->runtime_id != send.root->startGameRuntimeId()) ||
              !record->p2193_world.publish(send.root)) {
            MarkLatestClosing(*record, selected);
            return;
          }
          send.root.reset();
        }
        if (auto* submission = terrain.BlockSubmission(); submission &&
            prepared.packet->getId() == MinecraftPacketIds::UpdateBlock && prepared.packet->mSenderSubId == SubClientId::PrimaryClient) {
          submission->submitted2193(selected.sequence, prepared.packet->body());
        }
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
      if (prepared.packet) {
        P2193AddActorRejection rejected{
            ShouldObserveP2193AddActorRejection(route) ? this : nullptr, selected.sequence, "current"};
      }
    }
    getSelf().getLogger().info("MagicStar p2193_join stage=egress_rejected sequence={} packet_id={}",
                              selected.sequence, static_cast<int>(route.wireId));
  } catch (...) {}
  rejectLatestStartGame(source, recipientSubId, selected);
}

} // namespace magicstar

#endif
