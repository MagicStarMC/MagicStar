#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/Native/BroadcastTerrainSource.h"
#include "MagicStar/Native/MixedBlockSubmission.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/PacketAdapters/InventoryFeedbackObservation.h"
#include "MagicStar/PacketAdapters/P1001BodyPacket.h"
#include "MagicStar/PacketAdapters/P2225StartGameToP1001.h"
#include "MagicStar/PacketAdapters/p2168_start_game.h"
#include "MagicStar/PacketAdapters/p2193_world_egress.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/packet/AddActorPacket.h"
#include "mc/network/packet/RemoveActorPacket.h"
#include "mc/network/packet/SetActorDataPacket.h"
#include "mc/network/packet/StartGamePacket.h"
#include "mc/world/actor/DataItem2.h"
#include "mc/world/level/block/definition/ServerBlockProperty.h"

#if defined(_WIN32)
#include <Windows.h>
#endif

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
#if defined(_WIN32)
  static const bool enabled = []() noexcept {
    char value[9]{};
    const auto length = GetEnvironmentVariableA(
        "MAGICSTAR_P2193_ACTOR_REJECTION", value, static_cast<DWORD>(sizeof(value)));
    if (length != 8 || std::string_view(value, length) != "isolated") return false;
    constexpr std::wstring_view executable =
        L"";
    wchar_t path[executable.size() + 1]{};
    const auto pathLength = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(executable.size() + 1));
    return pathLength == executable.size() && std::wstring_view(path, pathLength) == executable;
  }();
  return enabled;
#else
  return false;
#endif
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
            registry.hashes == static_cast<bool>(startGame.mBlockNetworkIdsAreHashes) &&
            MatchesStartGameIdentity(target, startGame)) {
          forwardedRuntimeId = startGame.mRuntimeId.get().rawID;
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
  rejected.stage = "record";
  {
    std::scoped_lock lock(mIngressMutex);
    const auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
    if (!record) return {};
    rejected.stage = "publication";
    selected = record->p2193_world.select(route, record->p2193_resources.stackConfirmed(), displayBlockActor);
    if (selected.disposition != Disposition::Forward) {
      if (selected.disposition == Disposition::Skip) rejected.stage = nullptr;
      return {selected.disposition, {}};
    }
    runtimeId = record->p2193_world.startGameRuntimeId();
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
  rejected.stage = "commit";
  const auto publication = CommitP2193WorldPacket(expected, route, selected, projected);
  if (publication == Disposition::Reject) return {publication, {}};
  rejected.stage = nullptr;
  if (publication != Disposition::Forward) return {publication, {}};
  return {Disposition::Forward, std::move(outgoing), std::move(selected.minecart)};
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

  return record->p2193_world.commit(route, record->p2193_resources.stackConfirmed(), selected, projected);
}

bool MagicStar::CommitP2193ActorSend(
    LatestConnectionSelection const& expected, Packet const& packet, MinecraftPacketIds id,
    MinecartIdentities::Identity const& minecart) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  if (!record) return false;
  auto& minecarts = record->p2193_world.minecarts();
  if (id == MinecraftPacketIds::AddActor) {
    const auto& actor = static_cast<const AddActorPacket&>(packet);
    // A native send can reenter with SetActorData for the actor being announced.
    minecarts.publish(actor.mEntityId.get().rawID, actor.mRuntimeId.get().rawID, actor.mActorType.get());
  } else if (id == MinecraftPacketIds::RemoveActor) {
    const auto& actor = static_cast<const RemoveActorPacket&>(packet);
    minecarts.remove(actor.mEntityId.get().rawID);
  }
  return !minecart || minecarts.contains(minecart);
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
        const auto id = static_cast<MinecraftPacketIds>(route.wireId);
        if ((id == MinecraftPacketIds::AddActor || id == MinecraftPacketIds::RemoveActor || prepared.minecart) &&
            !CommitP2193ActorSend(selected, packet, id, prepared.minecart)) return;
        origin(source, *prepared.packet, recipientSubId);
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
