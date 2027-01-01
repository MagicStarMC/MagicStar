#    include "MagicStar/PacketAdapters/P120/P120OlderChat.h"
#include "MagicStar/MagicStar.h"
#if defined(MAGICSTAR_SHARED_WORLD)
#include "MagicStar/Registries/Items120.h"
#endif
#include "MagicStar/Native/DiagnosticEnvironment.h"
#if MAGICSTAR_MANAGED_RAKNET_LAB
#    include "MagicStar/Native/ManagedRakLab.h"
#endif

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "MagicStar/PacketAdapters/Common/InventoryFeedbackObservation.h"
#endif
#include "MagicStar/Native/BackendAbiValidator.h"
#include "MagicStar/Native/HookControlOperation.h"
#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/PacketAdapters/Common/PacketWire.h"

#include "ll/api/event/EventBus.h"
#include "ll/api/event/player/PlayerConnectEvent.h"
#include "ll/api/event/server/ServerStoppingEvent.h"
#include "ll/api/event/world/ServerLevelTickEvent.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/mod/RegisterHelper.h"
#include "ll/api/service/Bedrock.h"

#include "mc/network/NetworkConnection.h"
#include "mc/network/BatchedNetworkPeer.h"
#include "mc/network/NetworkSystem.h"
#include "mc/network/MinecraftPackets.h"
#include "mc/network/ServerNetworkHandler.h"
#include "mc/network/connection/DisconnectFailReason.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "MagicStar/Common/PacketCursor.h"
#    include "MagicStar/Native/P2225CompatibilityChecks.h"
#    include "MagicStar/Native/PacketBodyDigest.h"
#    include "MagicStar/PacketAdapters/P2168/P2168Inventory.h"
#    include "MagicStar/PacketAdapters/P2168/P2168LegacyTelemetry.h"
#    include "MagicStar/PacketAdapters/P2168/P2168PositionTracking.h"
#    include "MagicStar/PacketAdapters/P2193/P2193DataDrivenUi.h"
#    include "MagicStar/PacketAdapters/P2193/P2193PackControls.h"
#    include "MagicStar/PacketAdapters/P2225/P2225StartGameReader.h"
#    include "MagicStar/Runtime/TranslationCache.h"
#    if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
#        include "MagicStar/Runtime/MixedNativeLane.h"
#    endif
#    include "MagicStar/Native/LegacyTranslation.h"
#    include "MagicStar/Native/RuntimeConfig.h"
#    include "ll/api/event/player/PlayerAttackEvent.h"
#    include "mc/deps/core/string/HashedString.h"
#    include "mc/deps/core/utility/ReadOnlyBinaryStream.h"
#    include "mc/legacy/ActorRuntimeID.h"
#    include "mc/network/packet/SetActorDataPacket.h"
#    include "mc/world/actor/DataItem.h"
#    include "mc/legacy/ActorUniqueID.h"
#    include "mc/network/MinecraftPacketIds.h"
#    include "mc/network/NetworkIdentifierWithSubId.h"
#    include "mc/network/packet/InventoryContentPacket.h"
#    include "mc/network/packet/InventorySlotPacket.h"
#    include "mc/network/packet/NpcDialoguePacket.h"
#    include "mc/network/packet/StartGamePacket.h"
#    include "mc/world/actor/player/Player.h"
#    include "mc/world/level/Level.h"
#    include "mc/world/level/block/definition/ServerBlockProperty.h"
#    include <bit>
#    include <thread>
#endif

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
#    include "MagicStar/ConnectionProtocolRoutes.h"
#    include "MagicStar/MovementPositionProbe.h"
#    include "MagicStar/PacketAdapters/Common/BlockStateNetworkHash.h"
#    include "MagicStar/PacketAdapters/P1001/P1001ChunkDelivery.h"
#    include "MagicStar/PacketAdapters/P1001/P1001InboundAdapter.h"
#    include "MagicStar/PacketAdapters/P1001/P1001LoginFrame.h"
#    include "MagicStar/PacketAdapters/P1001/P1001InventoryAdapter.h"
#    include "MagicStar/PacketAdapters/P1001/P1001InventorySlotView.h"
#    include "MagicStar/PacketAdapters/P1001/P1001SoundAdapter.h"
#    include "MagicStar/PacketAdapters/P1001/P1001TransactionAdapter.h"
#    include "MagicStar/PacketAdapters/P1001/P1001GraphicsAdapter.h"
#    include "MagicStar/PacketAdapters/P1001/P1001AttributeLayerAdapter.h"
#    include "MagicStar/PacketAdapters/P1001/P1001StartGameAdapter.h"
#    include "MagicStar/PacketAdapters/P1001/P1001BodyPacket.h"
#    include "mc/deps/identity/edu_common/MessToken.h"
#    include "mc/network/packet/LoginPacket.h"
#    include "mc/network/packet/LoginPacketPayload.h"
#    include "mc/network/packet/ClientToServerHandshakePacket.h"
#    include "mc/network/MinecraftPackets.h"
#    include "mc/network/packet/SubChunkRequestPacket.h"
#    include "mc/network/packet/SubChunkPacket.h"
#    include "mc/network/packet/LevelChunkPacket.h"
#    include "mc/network/packet/ClientCacheStatusPacket.h"
#    include "mc/network/packet/ClientCacheBlobStatusPacket.h"
#    include "mc/network/packet/LevelSoundEventPacket.h"
#    include "mc/network/packet/InventoryTransactionPacket.h"
#    include "mc/network/packet/PlayerAuthInputPacket.h"
#    include "mc/network/packet/ClientMovementPredictionSyncPacket.h"
#    include "mc/network/packet/StartGamePacket.h"
#    include "mc/network/packet/BiomeDefinitionListPacket.h"
#    include "mc/network/packet/BossEventPacket.h"
#    include "mc/network/packet/GraphicsOverrideParameterPacket.h"
#    include "mc/network/packet/ClientboundAttributeLayerSyncPacket.h"
#    include "mc/network/packet/InventoryContentPacket.h"
#    include "mc/network/packet/InventorySlotPacket.h"
#    include "mc/world/item/ItemStack.h"
#    include "mc/world/level/block/Block.h"
#    include "mc/world/level/block/registry/BlockTypeRegistry.h"
#    include "mc/world/level/chunk/SubChunk.h"
#    include "mc/platform/threading/SpinLockImpl.h"
#    include "mc/world/level/Level.h"
#    include "mc/world/actor/ActorFlags.h"
#    include "mc/world/actor/player/Player.h"
#    include "mc/world/level/BlockPalette.h"
#    include "mc/deps/nbt/CompoundTagVariant.h"
#    include "mc/world/level/biome/serialization/BiomeDefinitionData.h"
#    include "mc/entity/components/PackedItemUseLegacyInventoryTransaction.h"
#    include "mc/deps/core/utility/ReadOnlyBinaryStream.h"
#    include "mc/world/inventory/transaction/ComplexInventoryTransaction.h"
#    include "mc/world/inventory/transaction/InventoryAction.h"
#    include "mc/world/inventory/transaction/ItemUseInventoryTransaction.h"
#    include "mc/world/inventory/transaction/ItemUseOnActorInventoryTransaction.h"
#    include "mc/world/inventory/transaction/ItemReleaseInventoryTransaction.h"
#    include "mc/world/level/block/LevelSoundEventMap.h"
#    include "mc/network/NetworkIdentifierWithSubId.h"
#    include "mc/network/MinecraftPacketIds.h"
#    include "mc/network/Packet.h"
#endif

#include <cstddef>
#include <cstdint>
#include <cmath>
#include <array>
#include <algorithm>
#include <atomic>
#include <memory>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <span>
#include <unordered_map>
#include <vector>

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
#    include <bit>
#    include <type_traits>
#    if !defined(_WIN32)
#        include <cstdlib>
#    endif
#endif

#if defined(_WIN32)
#    include <Windows.h>
#endif

namespace magicstar {
namespace {

constexpr int kCanonicalProtocol = ProtocolRegistry::kCanonicalProtocol;

static_assert(kCanonicalProtocol == 2225,
              "Update the native wire adapters before selecting another backend protocol");


#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
constexpr int kP1001Protocol = 1001;
static_assert(sizeof(LoginPacketPayload) == 16,
              "MagicStar requires the LL 26.20 Login payload layout");
static_assert(offsetof(LoginPacketPayload, mClientNetworkVersion) == 0,
              "MagicStar requires the Login protocol field at payload offset zero");
static_assert(std::is_base_of_v<LoginPacketPayload, LoginPacket>,
              "MagicStar requires LoginPacket to expose the generated Login payload base");
static_assert(std::is_base_of_v<Packet, ClientToServerHandshakePacket>,
              "MagicStar requires ClientToServerHandshakePacket to derive from Packet");
static_assert(offsetof(NetworkConnection, mId) == 0 && sizeof(decltype(NetworkConnection::mId)) == 176,
              "MagicStar requires the LL 26.20 connection identity layout");
static_assert(static_cast<int>(MinecraftPacketIds::SubChunkRequestPacket) == 175
              && static_cast<int>(MinecraftPacketIds::ResourcePackChunkRequest) == 84
              && static_cast<int>(MinecraftPacketIds::ClientCacheBlobStatusPacket) == 135,
              "MagicStar requires the pinned chunk request wire IDs");
static_assert(static_cast<int>(MinecraftPacketIds::InventoryContent) == 49
              && static_cast<int>(MinecraftPacketIds::InventorySlot) == 50
              && static_cast<int>(MinecraftPacketIds::MobArmorEquipment) == 32,
              "MagicStar requires the pinned inventory wire IDs");
static_assert(static_cast<int>(MinecraftPacketIds::ServerboundDiagnosticsPacket) == 315,
              "MagicStar requires the pinned diagnostics wire ID");
static_assert(static_cast<int>(MinecraftPacketIds::ClientCacheStatus) == 129
              && static_cast<int>(MinecraftPacketIds::ClientCacheMissResponsePacket) == 136
              && static_cast<int>(MinecraftPacketIds::FullChunkData) == 58
              && static_cast<int>(MinecraftPacketIds::SubChunkPacket) == 174,
              "MagicStar requires the pinned chunk delivery wire IDs");
#endif

using native::sessionIdentity;
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD || MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
using native::snapshotOutboundIdentifier;
#endif

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
using native::Sha256Lowercase;

static_assert(static_cast<int>(MinecraftPacketIds::ItemRegistryPacket) == 162,
              "MagicStar requires the pinned item registry wire ID");

bool TakeInventoryObservationBudget(ll::mod::NativeMod& mod) {
    static std::atomic<std::uint64_t> batches{0};
    constexpr std::uint64_t limit = 512;
    const auto batch = batches.fetch_add(1, std::memory_order_relaxed);
    if (batch == limit) mod.getLogger().info("MagicStar inventory_observation stage=budget_exhausted");
    return batch < limit;
}

#endif

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD

bool bindingPositionFinite(std::array<float, 3> const& position) {
    for (auto value : position) {
        if (!std::isfinite(value) || std::abs(value) > 30000000.0F) { return false; }
    }
    return true;
}

bool bindingPositionRequestable(std::array<float, 3> const& position) {
    if (!bindingPositionFinite(position)) { return false; }
    auto y = std::floor(static_cast<double>(position[1]) / 16.0);
    return y >= -127.0 && y <= 126.0;
}

unsigned bindingPositionRelation(std::array<float, 3> const& a, std::array<float, 3> const& b) {
    if (!bindingPositionFinite(a) || !bindingPositionFinite(b)) { return 0; }
    if (a == b) { return 1; }
    auto horizontal = std::abs(a[0] - b[0]) <= 0.001F && std::abs(a[2] - b[2]) <= 0.001F;
    if (horizontal && std::abs(a[1] - b[1]) <= 0.001F) { return 2; }
    return horizontal ? 3 : 4;
}

std::optional<RespawnBindingSample> readRespawnBindingSample(MinecraftPacketIds id, std::string_view body) {
    if ((id != MinecraftPacketIds::StartGame && id != MinecraftPacketIds::Respawn)
        || body.size() > (id == MinecraftPacketIds::StartGame ? packet_adapters::kStartGameBodyBudget : 23U)) {
        return std::nullopt;
    }
    std::size_t offset = 0;
    RespawnBindingSample sample;
    if (id == MinecraftPacketIds::StartGame) {
        if (!packet_adapters::wire::readVarUInt<std::uint64_t>(body, offset)) { return std::nullopt; }
        auto runtime = packet_adapters::wire::readVarUInt<std::uint64_t>(body, offset);
        if (!runtime || !packet_adapters::wire::readVarUInt<std::uint32_t>(body, offset)) { return std::nullopt; }
        sample.runtimeId = *runtime;
    }
    if (body.size() - offset < 12) { return std::nullopt; }
    for (auto& value : sample.position) {
        value = std::bit_cast<float>(packet_adapters::wire::little32(body.substr(offset, 4)));
        offset += 4;
    }
    if (id == MinecraftPacketIds::Respawn) {
        if (offset >= body.size() || static_cast<std::uint8_t>(body[offset++]) != 1) { return std::nullopt; }
        auto runtime = packet_adapters::wire::readVarUInt<std::uint64_t>(body, offset);
        if (!runtime || offset != body.size()) { return std::nullopt; }
        sample.runtimeId = *runtime;
    }
    return sample;
}

std::optional<packet_adapters::SoundEventIdentity> soundIdentityFromId(std::uint32_t id) {
    auto const& mapping = LevelSoundEventMap::map();
    auto entry = mapping.mLeft.find(static_cast<SharedTypes::Legacy::LevelSoundEvent>(id));
    if (entry == mapping.mLeft.end()) {
        return std::nullopt;
    }
    auto reverse = mapping.mRight.find(entry->second);
    if (reverse == mapping.mRight.end() || reverse->second != entry->first) {
        return std::nullopt;
    }
    return packet_adapters::SoundEventIdentity{id, entry->second};
}

std::optional<packet_adapters::SoundEventIdentity> soundIdentityFromName(std::string_view name) {
    auto const& mapping = LevelSoundEventMap::map();
    auto entry = mapping.mRight.find(std::string(name));
    if (entry == mapping.mRight.end()) {
        return std::nullopt;
    }
    auto reverse = mapping.mLeft.find(entry->second);
    if (reverse == mapping.mLeft.end() || reverse->second != entry->first) {
        return std::nullopt;
    }
    return packet_adapters::SoundEventIdentity{static_cast<std::uint32_t>(entry->second), reverse->second};
}
#endif

} // namespace

MagicStar& MagicStar::getInstance() {
    static MagicStar instance;
    return instance;
}

MagicStar::MagicStar() : mSelf(*ll::mod::NativeMod::current()) {}

bool MagicStar::load() {
    getSelf().getLogger().info("MagicStar F001 loading");
    return true;
}

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
void MagicStar::configureTranslationCache(int budgetMiB) {
    auto& logger = getSelf().getLogger();
    mTranslationCache.reset();
    try {
        if (budgetMiB) mTranslationCache = std::make_shared<TranslationCache>(std::size_t{1U << 20} * budgetMiB);
    } catch (...) {
        budgetMiB = 0;
        logger.warn("MagicStar could not allocate translation cache, using direct conversion");
    }
    logger.info("MagicStar translation_cache enabled={} budget_mib={}", budgetMiB != 0, budgetMiB);
    if (mTranslationCache) {
        logger.info("MagicStar subchunk_lookup stage={}", native::verifyNativeSubChunkLookup()
            ? "verified" : "native_writer");
    }
}
#endif

void MagicStar::onServerTick(ll::event::ServerLevelTickEvent& event) {
    (void)mSessions.purgeExpired();
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    sampleRespawnBindings(event.level());
    sampleMovementPositions(event.level());
#endif
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    std::vector<P2168DisconnectRequest> disconnects;
#endif
    std::optional<std::int64_t> tickGap;
    {
        std::scoped_lock lock(mIngressMutex);
        if (mIngressConnections.empty()) mDisconnectDiagnostics = {};
        else tickGap = mDisconnectDiagnostics.tick(DisconnectDiagnostics::Clock::now());
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        mLatestLevelThread = std::this_thread::get_id();
        // Retire idle peers without sweeping the ledger for every inbound packet.
        PurgeExpiredIngressLocked();
        if (mP120BootstrapReady.load(std::memory_order_acquire) && !isStopping()) {
            mIngressConnections.visitExpiredP120Logins(mSessions, std::chrono::steady_clock::now(),
                [this](IngressRecord& record, IngressLedger::Selection route) {
                    MarkLatestClosing(record, LatestConnectionSelection{std::move(route)}, P2168DisconnectRoute::Transport);
                });
        }
        disconnects.swap(mP2168Disconnects);
#endif
    }
    if (tickGap && !isStopping()) {
        try {
            getSelf().getLogger().warn("MagicStar server_tick stage=gap gap_ms={}", *tickGap);
        } catch (...) {}
    }
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    for (auto& request : disconnects) DisconnectP2168Peer(std::move(request));
    auto tick = mLatestPositionTick.fetch_add(1, std::memory_order_relaxed) + 1;
    sampleLatestPositions(event.level(), tick);
#if MAGICSTAR_MANAGED_RAKNET_LAB
    if (tick % 20 == 0 && lab::ownsListener()) lab::publishServerStatus(event.level());
#endif
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
    sampleMixedPlayers(event.level(), tick);
#endif
#elif !MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    (void)event;
#endif
}

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
template <typename NativeHook>
bool MagicStar::tryUnhook(char const* failureToken, char const* exceptionToken) {
    try {
        if (NativeHook::unhook()) {
            return true;
        }
        getSelf().getLogger().warn("{}", failureToken);
    } catch (...) {
        getSelf().getLogger().warn("{}", exceptionToken);
    }
    return false;
}
#endif

void MagicStar::bindIngress(
    NetworkIdentifier const& source, std::shared_ptr<BatchedNetworkPeer> const& peer,
    int protocol, std::uint64_t admission
) noexcept {
    try {
        auto identity = sessionIdentity(source);
        std::uint64_t sequence;
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        std::shared_ptr<const NetworkIdentifier> disconnect_source;
        if (UsesLegacyWorldIdentity(protocol)) {
            disconnect_source = snapshotOutboundIdentifier(source);
            if (!disconnect_source) return;
        }
#endif
        {
            std::scoped_lock lock(mIngressMutex);
            if (!peer || !IsRequestAdmissionCurrentLocked(admission)) return;
            PurgeExpiredIngressLocked();
            IngressRecord record{{}, std::move(identity), 0, source.mType, protocol};
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
            record.disconnect_source = std::move(disconnect_source);
#endif
            const auto bound = mIngressConnections.bind(peer, std::move(record));
            if (!bound) { return; }
            sequence = *bound;
        }
        getSelf().getLogger().info(
            "MagicStar ingress status=bind sequence={} protocol={} transport={}",
            sequence, protocol, static_cast<int>(source.mType)
        );
    } catch (...) {
        // Observation failure must preserve the native request result.
    }
}

void MagicStar::observeIngress(BatchedNetworkPeer const* peer,
                               std::string_view frame
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
                               ,
                               LatestConnectionSelection const& captured
#endif
                               ) noexcept {
  try {
    std::size_t offset = 0;
    auto header =
        packet_adapters::wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!header || (*header >> 10) != 0) {
      return;
    }
    std::uint64_t sequence;
    int protocol;
    NetworkIdentifier::Type transport;
    {
      std::scoped_lock lock(mIngressMutex);
      if (mHookLifecycle.load(std::memory_order_acquire) !=
          NativeHookLifecycle::Active) {
        return;
      }
      auto* record = mIngressConnections.findPeer(peer);
      if (!record || record->firstFrameObserved) return;
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
      if (captured.peer) {
        if (!IngressLedger::matches(peer, *record, captured)) return;
      } else if (OwnsLatestIngress(record->protocol, record->loginState)) {
        return;
      }
#endif
      const auto retained = IngressLedger::retain(peer, *record);
      if (!retained) return;
      record->firstFrameObserved = true;
      sequence = record->sequence;
      protocol = record->protocol;
      transport = record->transport;
    }
    getSelf().getLogger().info(
        "MagicStar ingress status=frame sequence={} protocol={} packet_id={} "
        "transport={}",
        sequence, protocol, *header & 0x3ffU, static_cast<int>(transport));
  } catch (...) {
    // Packet bodies and native frame delivery remain entirely unchanged.
  }
}

void MagicStar::revokeAdmissionsLocked() noexcept {
    if (mHookLifecycle.load(std::memory_order_relaxed) == NativeHookLifecycle::Active) {
        mHookLifecycle.store(NativeHookLifecycle::RemovalPending, std::memory_order_release);
    }
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    mLatestLoginReady.store(false, std::memory_order_release);
    mP2193LoginReady.store(false, std::memory_order_release);
    mP2259BootstrapReady.store(false, std::memory_order_release);
    mLatestStartGameReady.store(false, std::memory_order_release);
    mP2168BootstrapReady.store(false, std::memory_order_release);
    mP975BootstrapReady.store(false, std::memory_order_release);
    mP944BootstrapReady.store(false, std::memory_order_release);
    mP924BootstrapReady.store(false, std::memory_order_release);
    mP120BootstrapReady.store(0, std::memory_order_release);
    mP121BootstrapReady.store(0, std::memory_order_release);
#endif
}

void MagicStar::stopRuntimeAdmission(CallbackGate::Generation registration) noexcept {
    try {
        std::size_t count;
        {
            std::scoped_lock lock(mIngressMutex);
            if (!mCallbacks.ownsRegistration(registration)) return;
            mHookLifecycle.store(NativeHookLifecycle::Stopping, std::memory_order_release);
            mCallbacks.close();
            revokeAdmissionsLocked();
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
            mP2168Disconnects.clear();
            // Native teardown may send terminal controls until its peer closes.
            PurgeExpiredIngressLocked();
            count = mIngressConnections.closeForShutdown();
#else
            count = mIngressConnections.clear();
#endif
        }
#if MAGICSTAR_MANAGED_RAKNET_LAB
        lab::seal();
#endif
        getSelf().getLogger().info("MagicStar ingress status=stop count={}", count);
    } catch (...) {}
}

void MagicStar::clearRuntimeState() {
    {
        std::scoped_lock lock(mIngressMutex);
        (void)mIngressConnections.clear();
        mDisconnectDiagnostics = {};
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        mP2168Disconnects.clear();
        mLatestLevelThread = {};
#endif
    }
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    mProtocolRoutes.clear();
    mMovementProbeEnabled.store(false, std::memory_order_release);
    mMovementProbe.clear();
    clearRespawnBindings();
#endif
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    mTranslationCache.reset();
    mLatestMovementProbeEnabled.store(false, std::memory_order_release);
    mLatestMovementProbe.clear();
#endif
    mSessions.clear();
}

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
bool MagicStar::IsLatestLoginProtocolReady(int protocol) const {
  if (protocol == 1001) {
    return mLatestLoginReady.load(std::memory_order_acquire);
  }
  if (protocol == 2193) {
    return mP2193LoginReady.load(std::memory_order_acquire);
  }
  return UsesLegacyWorldIdentity(protocol) && IsLatestWorldProtocolReady(protocol);
}

bool MagicStar::IsLatestWorldProtocolReady(int protocol) const {
  if (const auto bit = P120ReadinessBit(protocol))
    return (mP120BootstrapReady.load(std::memory_order_acquire) & bit) != 0;
  switch (protocol) {
    case 2259:
      return mP2259BootstrapReady.load(std::memory_order_acquire);
    case 1001:
      return mLatestLoginReady.load(std::memory_order_acquire) &&
             mLatestStartGameReady.load(std::memory_order_acquire);
    case 975:
      return mP975BootstrapReady.load(std::memory_order_acquire);
    case 944:
      return mP944BootstrapReady.load(std::memory_order_acquire);
    case 924:
      return mP924BootstrapReady.load(std::memory_order_acquire);
    case 2168:
      // This publication includes the shared hooks and the separate 2168
      // contract; a 1001-specific codec failure must not change its meaning.
      return mP2168BootstrapReady.load(std::memory_order_acquire);
    default:
      return (packet_adapters::P121ReadinessBit(protocol) &
              mP121BootstrapReady.load(std::memory_order_acquire)) != 0;
  }
}

bool MagicStar::IsLatestLoginCurrent(LatestConnectionSelection const& expected,
                                     LatestLoginState expected_state) {
  std::scoped_lock lock(mIngressMutex);
  return FindLatestLoginRecord(expected, expected_state) != nullptr;
}

MagicStar::IngressRecord* MagicStar::FindLatestLoginRecord(
    LatestConnectionSelection const& expected, LatestLoginState expected_state) {
  auto* record = mIngressConnections.findUnique(expected);
  if (!record || record->loginState != expected_state ||
      mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active ||
      !IsLatestLoginProtocolReady(expected.protocol)) return nullptr;
  return record;
}

bool MagicStar::AcceptP2193ServerSend(LatestConnectionSelection const& expected,
                                      packet_adapters::P2193ServerSend send, std::string_view body) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  return record && record->protocol == 2193 && record->p2193_resources.acceptServerSend(send, body);
}

bool MagicStar::CanOmitP2193Registration(LatestConnectionSelection const& expected) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  // An empty offer can be confirmed before the loader dispatches its announcement.
  return record && record->protocol == 2193 &&
         (record->p2193_resources.resourcesOpen() || record->p2193_resources.stackConfirmed());
}

std::optional<std::uint64_t> MagicStar::P2193PlayNotificationRuntime(
    LatestConnectionSelection const& expected, MinecraftPacketIds packet_id) {
  std::scoped_lock lock(mIngressMutex);
  const auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  if (!record || record->protocol != 2193 || !record->p2193_resources.stackConfirmed() ||
      (!record->p2193_world.startGameForwarded() &&
       !packet_adapters::IsP2193PackControlNotification(static_cast<std::uint32_t>(packet_id)))) {
    return std::nullopt;
  }
  if (packet_adapters::IsP2193DataDrivenUiNotification(static_cast<std::uint32_t>(packet_id)) ||
      packet_id == MinecraftPacketIds::StructureTemplateDataExportResponse ||
      packet_id == MinecraftPacketIds::NpcDialoguePacket ||
      packet_id == MinecraftPacketIds::EditorNetworkPacket) {
    if (!record->p2193_world.spawnForwarded()) return std::nullopt;
    const auto session = mSessions.lookup(record->identity.ownerKey);
    if (!session || session->state != SessionState::Authenticated || session->protocol != 2193 ||
        session->connectionToken != record->identity.connectionToken) return std::nullopt;
    if (packet_id == MinecraftPacketIds::EditorNetworkPacket &&
        (!record->authenticated_player ||
         record->authenticated_player->runtime_id != record->p2193_world.startGameRuntimeId())) return std::nullopt;
  }
  switch (packet_id) {
    case MinecraftPacketIds::ContainerOpen:
    case MinecraftPacketIds::ContainerClose:
    case MinecraftPacketIds::ContainerSetData:
      if (!record->p2193_world.spawnForwarded() || !record->p2193_world.itemBinding()) return std::nullopt;
      break;
    case MinecraftPacketIds::ChangeDimension:
    case MinecraftPacketIds::PlayerAction:
      if (!record->p2193_world.spawnForwarded()) return std::nullopt;
      break;
    default:
      break;
  }
  return record->p2193_world.startGameRuntimeId();
}

P2193SoundDelivery::Decision MagicStar::QueueP2193Sound(
    LatestConnectionSelection const& expected, Packet const& original, packet_adapters::P2193SoundPacket sound) {
  auto outgoing = std::make_unique<packet_adapters::P1001BodyPacket>(original, std::move(sound.body));
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  if (!record || record->protocol != 2193 || !record->p2193_world.startGameForwarded() ||
      !record->p2193_resources.stackConfirmed()) return P2193SoundDelivery::Decision::Omit;
  if (!record->p2193_sound_outbox) record->p2193_sound_outbox.emplace();
  return record->p2193_sound_outbox->enqueue(std::move(sound), std::move(outgoing));
}

P2193SoundDelivery::PacketPtr MagicStar::NextP2193Sound(LatestConnectionSelection const& expected) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  if (!record || !record->p2193_sound_outbox) return {};
  return record->p2193_sound_outbox->next();
}

LatestConnectionSelection MagicStar::CaptureLatestIngressSelection(
    BatchedNetworkPeer const* peer, bool& observeFirstFrame, std::string_view& pendingLoadingEnd) {
  std::scoped_lock lock(mIngressMutex);
  LatestConnectionSelection captured;
  auto* record = mIngressConnections.findPeer(peer);
  observeFirstFrame = !record || !record->firstFrameObserved;
  if (!record || !OwnsLatestIngress(record->protocol, record->loginState)) return captured;
  auto retained = IngressLedger::retain(peer, *record);
  if (!retained) return captured;

  captured.protocol = record->protocol;
  captured.sequence = record->sequence;
  captured.connection_identity = record->identity;
  captured.peer = std::move(retained);
  captured.disposition = LatestStartGameDisposition::Reject;
  if (record->initialLoading.pendingEnd() && packet_adapters::NeedsLegacyInitialLoadingEnd(record->protocol) &&
      record->loginState == LatestLoginState::Forwarded && record->startGameForwarded && record->startGameRuntimeId &&
      mIngressConnections.findUnique(captured) == record &&
      record->authenticated_player && record->authenticated_player->runtime_id == record->startGameRuntimeId &&
      mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Active &&
      IsLatestWorldProtocolReady(record->protocol) &&
      mSessions.isAuthenticated(record->identity.ownerKey, record->identity.connectionToken, record->protocol)) {
    pendingLoadingEnd = packet_adapters::kP2225InitialLoadingEndFrame;
    record->initialLoading.finish();
  }
  return captured;
}

#endif

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
bool MagicStar::BlocksInactiveLegacyIngress(NetworkIdentifier const& source) noexcept {
  try {
    const auto identity = sessionIdentity(source);
    std::scoped_lock lock(mIngressMutex);
    const auto found = mIngressConnections.findIdentity(identity);
    return found.status == IngressIdentityStatus::Collision ||
           (found.record && OwnsLatestIngress(found.record->protocol, found.record->loginState));
  } catch (...) { return true; }
}

bool MagicStar::BlocksInactiveLegacyIngress(BatchedNetworkPeer const* peer) noexcept {
  try {
    std::scoped_lock lock(mIngressMutex);
    const auto* record = mIngressConnections.findPeer(peer);
    return record && OwnsLatestIngress(record->protocol, record->loginState) &&
           IngressLedger::retain(peer, *record);
  } catch (...) { return true; }
}

static constexpr unsigned kJoinSendObservationLimit = 64;

LatestConnectionSelection MagicStar::SelectLatestConnection(
    NetworkIdentifier const& source) {
  LatestConnectionSelection selected;
  selected.connection_identity = sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  const bool stopping = isStopping();
  if (stopping) PurgeExpiredIngressLocked();
  const auto found = mIngressConnections.findIdentity(selected.connection_identity);
  // Ambiguity includes native peers, even before protocol filtering.
  if (found.status == IngressIdentityStatus::Collision) {
    selected.disposition = LatestStartGameDisposition::Reject;
    return selected;
  }
  const auto* match = found.record;
  if (!match) return selected;
  selected.protocol = match->protocol;
  selected.sequence = match->sequence;
  if (match->protocol != 1001 && match->protocol != 2168 &&
      !OwnsLatestIngress(match->protocol, match->loginState)) {
    return selected;
  }
  selected.disposition = LatestStartGameDisposition::Reject;
  selected.peer = IngressLedger::retain(found.address, *match);
  if (!selected.peer || stopping) return selected;
  if (match->p2168_inventory.ready()) {
    selected.item_binding = match->p2168_inventory.binding();
  }
  selected.p975_item_binding = match->p975_inventory.binding();
  selected.p944_item_binding = match->p944_inventory.binding();
  if (match->startGameForwarded) selected.recipientRuntimeId = match->startGameRuntimeId;
  if (selected.protocol == 2193 && IsLatestLoginProtocolReady(2193) &&
      match->loginState == LatestLoginState::Forwarded &&
      mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Active) {
    selected.disposition = LatestStartGameDisposition::Joining;
  } else if (IsLatestWorldProtocolReady(selected.protocol) &&
      match->loginState == LatestLoginState::Forwarded &&
      mHookLifecycle.load(std::memory_order_acquire) ==
          NativeHookLifecycle::Active) {
    selected.disposition = LatestStartGameDisposition::Convert;
    selected.observeJoinSends = match->joinSendObservations < kJoinSendObservationLimit;
  } else if (match->loginState == LatestLoginState::AwaitingLogin &&
             mHookLifecycle.load(std::memory_order_acquire) ==
                 NativeHookLifecycle::Active &&
             IsLatestLoginProtocolReady(selected.protocol)) {
    selected.disposition = LatestStartGameDisposition::Negotiating;
  }
  return selected;
}

bool MagicStar::IsLatestConnectionCurrent(NetworkIdentifier const& source, LatestConnectionSelection const& expected) {
    return SelectLatestConnection(source).matchesRoute(expected);
}

bool MagicStar::IsCurrentLegacyWorldSelection(NetworkIdentifier const& source, LatestConnectionSelection const& expected) {
    if (!native::matchesSessionIdentity(source, expected.connection_identity)) return false;
    std::scoped_lock lock(mIngressMutex);
    return FindLegacyWorldRecord(expected.connection_identity, expected) != nullptr;
}

bool MagicStar::PublishDisplayActor(LatestConnectionSelection const& expected,
                                    std::int64_t unique_id, std::uint64_t runtime_id,
                                    std::string_view actor_type) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLegacyWorldRecord(expected.connection_identity, expected);
  if (!record) return false;
  // Native send can reenter with the first SetActorData for this actor.
  record->display_minecarts.publish(unique_id, runtime_id, actor_type);
  return true;
}

MinecartIdentities::Identity MagicStar::CaptureDisplayMinecart(
    LatestConnectionSelection const& expected, SetActorDataPacket const& update) {
  if (std::ranges::none_of(*update.mPackedItems, [](const auto& item) {
        return item && item->getId() == static_cast<DataItem::ID>(ActorDataIDs::DisplayTileRuntimeId) &&
               item->getType() == DataItemType::Int;
      })) return nullptr;
  std::scoped_lock lock(mIngressMutex);
  const auto* record = FindLegacyWorldRecord(expected.connection_identity, expected);
  return record ? record->display_minecarts.find(update.mId.get().rawID) : nullptr;
}

bool MagicStar::IsDisplayMinecartCurrent(
    LatestConnectionSelection const& expected, MinecartIdentities::Identity const& minecart) {
  std::scoped_lock lock(mIngressMutex);
  const auto* record = FindLegacyWorldRecord(expected.connection_identity, expected);
  return record && record->display_minecarts.contains(minecart);
}

void MagicStar::RemoveDisplayMinecart(LatestConnectionSelection const& expected, std::int64_t unique_id) {
  std::scoped_lock lock(mIngressMutex);
  if (auto* record = FindLegacyWorldRecord(expected.connection_identity, expected)) {
    record->display_minecarts.remove(unique_id);
  }
}

void MagicStar::ClearDisplayMinecarts(LatestConnectionSelection const& expected) {
  std::scoped_lock lock(mIngressMutex);
  if (auto* record = FindLegacyWorldRecord(expected.connection_identity, expected)) {
    record->display_minecarts.clear();
  }
}

MagicStar::IngressRecord* MagicStar::FindP2168RegistrySendRecord(
    SessionIdentity const& identity,
    LatestConnectionSelection const& expected) {
  return expected.protocol == 2168 ? FindLegacyWorldRecord(identity, expected) : nullptr;
}

MagicStar::IngressRecord* MagicStar::FindLegacyWorldRecord(
    SessionIdentity const& identity, LatestConnectionSelection const& expected) {
  if (expected.disposition != LatestStartGameDisposition::Convert ||
      !UsesLegacyWorldIdentity(expected.protocol) ||
      identity != expected.connection_identity ||
      mHookLifecycle.load(std::memory_order_acquire) !=
          NativeHookLifecycle::Active ||
      !IsLatestWorldProtocolReady(expected.protocol)) {
    return nullptr;
  }
  auto* record = mIngressConnections.findUnique(expected);
  return record && record->loginState == LatestLoginState::Forwarded ? record : nullptr;
}

bool MagicStar::MixedBlockObservationEnabled() const noexcept {
  static const bool enabled = native::DiagnosticRequested("MAGICSTAR_MIXED_BLOCK_OBSERVATION");
  return enabled;
}

bool MagicStar::InventoryObservationEnabled() const noexcept {
  static const bool enabled = native::DiagnosticRequested("MAGICSTAR_INVENTORY_OBSERVATION");
  return enabled;
}

bool MagicStar::InventoryRequestBodyObservationEnabled() const noexcept {
  static const bool enabled = native::DiagnosticRequested("MAGICSTAR_INVENTORY_REQUEST_BODIES");
  return enabled;
}

void MagicStar::ObserveInventoryRequests(
    LatestConnectionSelection const& selected,
    packet_adapters::InventoryRequestObservation const& observed) noexcept {
  try {
    static std::atomic<std::uint64_t> batches{0};
    constexpr std::uint64_t limit = 512;
    const auto batch = batches.fetch_add(1, std::memory_order_relaxed);
    auto& logger = getSelf().getLogger();
    if (batch == limit) logger.info("MagicStar inventory_observation stage=request_budget_exhausted");
    if (batch >= limit) return;
    const auto ids = observed.captured();
    for (std::size_t index = 0; index < ids.size(); ++index)
      logger.info("MagicStar inventory_observation stage=request_forwarded protocol={} sequence={} packet_id={} "
                  "request_id={} index={} count={}", selected.protocol, selected.sequence,
                  observed.packet_id, ids[index], index, observed.total);
    if (ids.size() != observed.total)
      logger.info("MagicStar inventory_observation stage=request_truncated protocol={} sequence={} packet_id={} count={}",
                  selected.protocol, selected.sequence, observed.packet_id, observed.total);
  } catch (...) {}
}

void MagicStar::ObserveInventoryResponses(
    LatestConnectionSelection const& selected,
    packet_adapters::InventoryResponseObservation const& observed) noexcept {
  try {
    if (observed.captured == 0 || !TakeInventoryObservationBudget(getSelf())) return;
    auto& logger = getSelf().getLogger();
    for (std::uint32_t index = 0; index < observed.captured; ++index) {
      const auto& [request_id, status] = observed.entries[index];
      logger.info("MagicStar inventory_observation stage=response_submitted protocol={} sequence={} "
                  "request_id={} status={} index={} count={}",
                  selected.protocol, selected.sequence, request_id, static_cast<unsigned>(status), index, observed.total);
    }
    if (observed.captured != observed.total)
      logger.info("MagicStar inventory_observation stage=response_truncated protocol={} sequence={} count={}",
                  selected.protocol, selected.sequence, observed.total);
  } catch (...) {}
}

void MagicStar::ObserveInventoryUpdate(
    LatestConnectionSelection const& selected, MinecraftPacketIds id, std::string_view body) noexcept {
  const auto packet_id = static_cast<std::uint32_t>(id);
  if ((id != MinecraftPacketIds::InventoryContent && id != MinecraftPacketIds::InventorySlot) ||
      !InventoryObservationEnabled()) return;
  try {
    const auto update = packet_adapters::ReadSentInventoryUpdateObservation(packet_id, body);
    if (update) ObserveInventoryUpdate(selected, id, *update);
  } catch (...) {}
}

void MagicStar::ObserveInventoryUpdate(
    LatestConnectionSelection const& selected, MinecraftPacketIds id,
    packet_adapters::InventoryUpdateObservation const& update) noexcept {
  try {
    if (!TakeInventoryObservationBudget(getSelf())) return;
    getSelf().getLogger().info(
        "MagicStar inventory_observation stage=update_submitted protocol={} sequence={} packet_id={} "
        "window={} slot_or_count={}",
        selected.protocol, selected.sequence, static_cast<std::uint32_t>(id), update.window, update.slot_or_count);
  } catch (...) {}
}

void MagicStar::ObserveP2168Telemetry(LatestConnectionSelection const& selected,
                                      packet_adapters::P2168TelemetryStatus status) noexcept {
  try {
    const unsigned outcome = 1U << static_cast<unsigned>(status);
    {
      std::scoped_lock lock(mIngressMutex);
      auto* record = FindP2168RegistrySendRecord(selected.connection_identity, selected);
      if (!record || (record->telemetry_outcomes_observed & outcome) != 0) return;
      record->telemetry_outcomes_observed |= outcome;
    }
    getSelf().getLogger().info("MagicStar p2168_gameplay stage=telemetry sequence={} packet_id=65 status={}",
                               selected.sequence, static_cast<int>(status));
  } catch (...) {}
}

void MagicStar::ObserveP2168FilteredLevelEvent(
    LatestConnectionSelection const& selected, packet_adapters::LegacyLevelEventStatus status,
    std::string_view body) noexcept {
  try {
    {
      std::scoped_lock lock(mIngressMutex);
      auto* record = FindP2168RegistrySendRecord(selected.connection_identity, selected);
      if (!record || record->filtered_level_event_observations >= 8) return;
      ++record->filtered_level_event_observations;
    }
    packet_adapters::detail::PacketCursor cursor(body);
    const auto event_id = cursor.signed32();
    cursor.skip(12);
    const auto event_data = cursor.signed32();
    getSelf().getLogger().info(
        "MagicStar p2168_gameplay stage=level_event_filtered sequence={} event_id={} event_data={} status={}",
        selected.sequence, event_id, event_data, static_cast<int>(status));
  } catch (...) {}
}

void MagicStar::MarkLegacySpawnForwarded(LatestConnectionSelection const& selected) noexcept {
  try {
    std::scoped_lock lock(mIngressMutex);
    auto* record = selected.protocol == 1001 ? FindLatestLoginRecord(selected, LatestLoginState::Forwarded)
                                             : FindLegacyWorldRecord(selected.connection_identity, selected);
    if (record) record->spawnForwarded = true;
  } catch (...) {}
}

bool MagicStar::CanSendLegacyDataDrivenUi(LatestConnectionSelection const& selected) {
  if (selected.disposition != LatestStartGameDisposition::Convert) return false;
  std::scoped_lock lock(mIngressMutex);
  const auto* record = selected.protocol == 1001 ? FindLatestLoginRecord(selected, LatestLoginState::Forwarded)
                                                 : FindLegacyWorldRecord(selected.connection_identity, selected);
  return record && HasMatchingSpawnedPlayer(*record) &&
         mSessions.isAuthenticated(record->identity.ownerKey, record->identity.connectionToken, selected.protocol);
}

bool MagicStar::CanSendP2168EditorNetwork(LatestConnectionSelection const& selected) {
  std::scoped_lock lock(mIngressMutex);
  const auto* record = FindP2168RegistrySendRecord(selected.connection_identity, selected);
  return record && record->spawnForwarded && record->authenticated_player &&
         record->authenticated_player->runtime_id == record->startGameRuntimeId &&
         mSessions.isAuthenticated(record->identity.ownerKey, record->identity.connectionToken, 2168);
}

bool MagicStar::SkipP2168UnadaptedEgress(
    LatestConnectionSelection const& selected, MinecraftPacketIds id) {
  {
    std::scoped_lock lock(mIngressMutex);
    auto* record = FindP2168RegistrySendRecord(selected.connection_identity, selected);
    if (!record || !record->startGameForwarded || !record->spawnForwarded ||
        !record->p2168_inventory.ready() || !record->authenticated_player ||
        record->authenticated_player->runtime_id != record->startGameRuntimeId) return false;
    const auto session = mSessions.lookup(record->identity.ownerKey);
    if (!session || session->state != SessionState::Authenticated ||
        session->protocol != 2168 || session->connectionToken != record->identity.connectionToken) return false;
    if (record->unadapted_egress_observations >= 8) return true;
    ++record->unadapted_egress_observations;
  }
  try {
    getSelf().getLogger().info("MagicStar p2168_gameplay stage=unadapted_egress_skipped sequence={} packet_id={}",
                              selected.sequence, static_cast<int>(id));
  } catch (...) {}
  return true;
}

void MagicStar::observeLatestJoinSend(LatestConnectionSelection const& selected,
                                      MinecraftPacketIds id) noexcept {
  try {
    if (!selected.observeJoinSends) return;
    std::uint64_t sequence;
    unsigned ordinal;
    {
      std::scoped_lock lock(mIngressMutex);
      auto* record = mIngressConnections.findUnique(selected);
      if (!record || record->loginState != LatestLoginState::Forwarded ||
          isStopping() ||
          mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active ||
          !IsLatestWorldProtocolReady(record->protocol) ||
          record->joinSendObservations >= kJoinSendObservationLimit) return;
      sequence = record->sequence;
      ordinal = ++record->joinSendObservations;
    }
    // Observe send entry only: an adapter or the native send can still reject
    // this packet.
    getSelf().getLogger().info(
        "MagicStar latest_join stage=send_enter sequence={} ordinal={} "
        "packet_id={}",
        sequence, ordinal, static_cast<int>(id));
  } catch (...) {
  }
}

void MagicStar::observeLatestBlockDefinitions(
    NetworkIdentifier const& source, LatestConnectionSelection const& expected,
    StartGamePacket const& packet) noexcept {
  if (!expected.peer) {
    return;
  }
  try {
    auto identity = sessionIdentity(source);
    std::uint64_t sequence;
    {
      std::scoped_lock lock(mIngressMutex);
      auto* record = mIngressConnections.findExact(expected);
      if (!record || record->loginState != LatestLoginState::Forwarded ||
          record->identity != identity ||
          mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active ||
          !IsLatestWorldProtocolReady(record->protocol) ||
          record->blockDefinitionsObserved) return;
      record->blockDefinitionsObserved = true;
      sequence = record->sequence;
    }
    // Names and root keys distinguish advertised definitions without retaining
    // tag values.
    constexpr std::size_t maxEntries = 128;
    constexpr std::size_t maxBytes = 16U * 1024U;
    auto safeToken = [](std::string_view token) {
      return !token.empty() && token.size() <= 256 &&
             std::all_of(token.begin(), token.end(), [](unsigned char c) {
               return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9') || c == '_' || c == ':' ||
                      c == '.' || c == '/' || c == '-';
             });
    };
    std::string entries;
    std::size_t observed = 0;
    auto const& definitions = packet.mBlockProperties.get();
    for (auto const& definition : definitions) {
      if (observed == maxEntries) {
        break;
      }
      std::string_view name = definition.mName.get();
      auto const& tags = definition.mTag->mTags;
      if (!safeToken(name) || tags.size() > 128) {
        break;
      }
      std::vector<std::string_view> keys;
      for (auto const& tag : tags) {
        if (!safeToken(tag.first)) {
          break;
        }
        keys.emplace_back(tag.first);
      }
      if (keys.size() != tags.size()) {
        break;
      }
      std::sort(keys.begin(), keys.end());
      std::size_t entryBytes = name.size() + 3;
      for (auto key : keys) {
        entryBytes += key.size() + 1;
      }
      if (entryBytes > maxBytes - entries.size()) {
        break;
      }
      std::string entry(name);
      entry.push_back('[');
      for (auto key : keys) {
        entry.append(key);
        entry.push_back(',');
      }
      entry.append("];");
      if (entry.size() > maxBytes - entries.size()) {
        break;
      }
      entries.append(entry);
      ++observed;
    }
    getSelf().getLogger().info(
        "MagicStar latest_block_definitions sequence={} total={} observed={} "
        "truncated={} entries={}",
        sequence, definitions.size(), observed, observed != definitions.size(),
        entries);
  } catch (...) {
  }
}

void MagicStar::rejectLatestStartGame(
    NetworkIdentifier const& source, SubClientId recipientSubId, LatestConnectionSelection const& expected
) noexcept {
    if (!expected.peer) { return; }
    try {
        auto identity = sessionIdentity(source);
        if (UsesLegacyWorldIdentity(expected.protocol)) {
            if (identity.ownerKey == expected.connection_identity.ownerKey &&
                identity.connectionToken == expected.connection_identity.connectionToken) {
                RejectLatestIngressSelection(expected);
            }
            return;
        }
        bool matched = false;
        {
            std::scoped_lock lock(mIngressMutex);
            auto* record = mIngressConnections.findExact(expected);
            if (record && record->identity == identity && record->loginState != LatestLoginState::Closing) {
                IngressLedger::rejectLogin(*record, mSessions);
                record->p2193_recipes.close();
                record->p671_recipes.close();
                matched = true;
            }
        }
        // A close during serialization can remove the original route. Never
        // disconnect a later connection merely because its identifier matches.
        auto closing = expected;
        closing.disposition = LatestStartGameDisposition::Reject;
        if (matched && IsLatestConnectionCurrent(source, closing)) {
            if (auto handler = ll::service::getServerNetworkHandler()) {
                handler->disconnectClient(source, recipientSubId,
                    expected.protocol == 2193 ? Connection::DisconnectFailReason::VersionMismatch
                                              : Connection::DisconnectFailReason::BadPacket);
            }
        }
    } catch (...) {}
}

void MagicStar::noteLatestMovementInput(BatchedNetworkPeer const* peer, std::uint64_t sequence) noexcept {
    if (!mLatestMovementProbeEnabled.load(std::memory_order_acquire)) { return; }
    try {
        SessionIdentity identity;
        {
            std::scoped_lock lock(mIngressMutex);
            const auto* record = mIngressConnections.findPeer(peer);
            if (!record || !IngressLedger::retain(peer, *record) || record->sequence != sequence ||
                record->protocol != 1001 || record->loginState != LatestLoginState::Forwarded ||
                !record->startGameForwarded) return;
            identity = record->identity;
        }
        auto session = mSessions.lookup(identity.ownerKey);
        if (!session || session->protocol != 1001 || session->connectionToken != identity.connectionToken
            || session->state != SessionState::Authenticated) { return; }
        auto tick = mLatestPositionTick.load(std::memory_order_relaxed);
        if (!mLatestMovementProbe.noteInput(identity.ownerKey, identity.connectionToken, tick)) { return; }

        bool routeCurrent = false;
        {
            std::scoped_lock lock(mIngressMutex);
            const auto* record = mIngressConnections.findPeer(peer);
            routeCurrent = record && IngressLedger::retain(peer, *record) && record->sequence == sequence
                && record->protocol == 1001 && record->loginState == LatestLoginState::Forwarded
                && record->startGameForwarded && record->identity == identity;
        }
        auto currentSession = mSessions.lookup(identity.ownerKey);
        if (!routeCurrent || !currentSession || currentSession->protocol != 1001
            || currentSession->connectionToken != identity.connectionToken
            || currentSession->state != SessionState::Authenticated) {
            mLatestMovementProbe.erase(identity.ownerKey, identity.connectionToken);
        }
    } catch (...) {
        mLatestMovementProbeEnabled.store(false, std::memory_order_release);
        mLatestMovementProbe.clear();
        getSelf().getLogger().warn("MagicStar p1001 movement_probe status=unavailable");
    }
}

void MagicStar::observeLatestAttack(ll::event::PlayerAttackEvent& event) noexcept {
    if (!mLatestMovementProbeEnabled.load(std::memory_order_acquire)) { return; }
    try {
        auto& player = event.self();
        auto& target = event.target();
        if (player.getClientSubId() != SubClientId::PrimaryClient || !target.isInWorld() || !target.hasUniqueID()
            || player.getDimensionId() != target.getDimensionId()) { return; }
        auto identity = sessionIdentity(player.getNetworkIdentifier());
        auto session = mSessions.lookup(identity.ownerKey);
        if (!session || session->protocol != 1001 || session->state != SessionState::Authenticated
            || session->connectionToken != identity.connectionToken) { return; }
        auto playerRuntime = player.getRuntimeID().rawID;
        auto targetRuntime = target.getRuntimeID().rawID;
        auto tick = mLatestPositionTick.load(std::memory_order_relaxed);
        std::scoped_lock lock(mIngressMutex);
        mIngressConnections.visitIdentity(identity, [&](const BatchedNetworkPeer* peer, IngressRecord& record) {
            auto retained = IngressLedger::retain(peer, record);
            if (!retained || record.protocol != 1001 ||
                record.loginState != LatestLoginState::Forwarded || !record.startGameForwarded
                || record.startGameRuntimeId != playerRuntime
                || record.attackRuntimeId != targetRuntime || tick < record.attackInputTick
                || tick - record.attackInputTick > 4 || record.attackHealth) return true;
            // LL publishes this event before Player::attack; observe, never cancel or change it.
            record.attackHealth = IngressRecord::AttackHealth{targetRuntime, target.getOrCreateUniqueID().rawID, tick, target.getHealth()};
            record.attackRuntimeId = 0;
            return false;
        });
    } catch (...) {}
}

#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
void MagicStar::sampleMixedPlayers(Level& level, std::uint64_t tick) noexcept {
    static const bool observePair = native::DiagnosticRequested("MAGICSTAR_MIXED_PLAYER_OBSERVATION");
    static const bool observeShield = native::DiagnosticRequested("MAGICSTAR_SHIELD_OBSERVATION");
    static std::atomic<unsigned> shieldReceipts{0};
    constexpr unsigned receiptLimit = 12000;
    const bool pairTick = observePair && tick % 20 == 0;
    const bool shieldTick = observeShield && shieldReceipts.load(std::memory_order_relaxed) < receiptLimit;
    if (!pairTick && !shieldTick) return;
    // Never combine samples from different ticks or retain a Player across a tick.
    try {
        using Type = NetworkIdentifier::Type;
        struct Candidate {
            std::unique_ptr<NetworkIdentifier> source;
            SessionIdentity identity;
            std::uint64_t runtimeId = 0;
            std::shared_ptr<BatchedNetworkPeer> peer;
            std::uint64_t sequence = 0;
            int protocol = 0;
            bool mainShield = false, offhandShield = false;
            bool raising = false, blocking = false, blocked = false, damaged = false;
        };
        Candidate first, second;
        unsigned count = 0;
        level.forEachPlayer([&](Player& player) {
            if (++count > 2) return false;
            if (player.getClientSubId() != SubClientId::PrimaryClient || !player.isPlayerInitialized()) return true;
            const auto& id = player.getNetworkIdentifier();
            if (id.mType != Type::RakNet && id.mType != Type::NetherNet) return true;
            auto& target = count == 1 ? first : second;
            target.source = snapshotOutboundIdentifier(id);
            target.identity = sessionIdentity(id);
            target.runtimeId = player.getRuntimeID().rawID;
            if (shieldTick) {
                const auto shield = [](const ItemStack& item) {
                    return item && item.getTypeName() == "minecraft:shield";
                };
                target.mainShield = shield(player.getSelectedItem());
                target.offhandShield = shield(player.getOffhandSlot());
                target.raising = player.getStatusFlag(ActorFlags::TransitionBlocking);
                target.blocking = player.getStatusFlag(ActorFlags::Blocking);
                target.blocked = player.getStatusFlag(ActorFlags::BlockedUsingShield);
                target.damaged = player.getStatusFlag(ActorFlags::BlockedUsingDamagedShield);
            }
            return true;
        });
        if (!count || count > 2 || (count == 1 && !shieldTick) || !first.source || !first.runtimeId) return;
        if (count == 2 && (!second.source || !second.runtimeId || first.runtimeId == second.runtimeId)) return;
        Candidate* candidates[]{&first, &second};
        const auto players = std::span(candidates).first(count);
        auto network = ll::service::getNetworkSystem();
        if (!network) return;
        {
            std::scoped_lock lock(*network->mConnectionsMutex);
            for (auto* target : players) {
                auto* connection = network->getConnectionFromId(*target->source);
                if (!connection || !(target->peer = connection->mBatchedPeer.lock())) return;
            }
        }
        if (count == 2 && (first.peer.get() == second.peer.get() ||
            (!first.peer.owner_before(second.peer) && !second.peer.owner_before(first.peer)))) return;
        {
            std::scoped_lock lock(mIngressMutex);
            if (mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active) return;
            for (auto* target : players) {
                const auto match = mIngressConnections.findIdentity(target->identity);
                const auto* record = match.record;
                if (!record || !record->sequence || record->transport != target->source->mType ||
                    !SameIngressPeer(IngressLedger::retain(match.address, *record), target->peer)) return;
                const auto session = mSessions.lookup(target->identity.ownerKey);
                if (!session || session->state != SessionState::Authenticated ||
                    session->connectionToken != target->identity.connectionToken ||
                    session->protocol != record->protocol) return;
                if (record->protocol != kCanonicalProtocol) {
                    const auto lane = record->transport == Type::RakNet ? MixedNativeLane::RakNet : MixedNativeLane::NetherNet;
                    const auto* route = FindMixedNativeRoute(record->protocol);
                    if (!route || !route->accepts(lane) ||
                        record->loginState != LatestLoginState::Forwarded || !record->authenticated_player ||
                        record->authenticated_player->runtime_id != target->runtimeId) return;
                    if (record->protocol == 2193 &&
                        (!record->p2193_resources.stackConfirmed() || !record->p2193_world.spawnForwarded() ||
                         record->p2193_world.startGameRuntimeId() != target->runtimeId)) return;
                } else if (record->loginState != LatestLoginState::None) return;
                target->sequence = record->sequence;
                target->protocol = record->protocol;
            }
        }
        if (count == 2 && first.sequence == second.sequence) return;
        if (shieldTick) {
            for (const auto* player : players) {
                // Keep every blocking tick, including short hit flags, with an idle heartbeat.
                if (tick % 20 && !player->raising && !player->blocking && !player->blocked && !player->damaged)
                    continue;
                if (shieldReceipts.fetch_add(1, std::memory_order_relaxed) >= receiptLimit) break;
                getSelf().getLogger().info(
                    "MagicStar shield_state tick={} sequence={} protocol={} transport={} main={} offhand={} "
                    "raising={} blocking={} blocked={} damaged={}",
                    tick, player->sequence, player->protocol, static_cast<int>(player->source->mType),
                    player->mainShield, player->offhandShield, player->raising, player->blocking,
                    player->blocked, player->damaged);
            }
        }
        if (!pairTick || count != 2) return;
        if (first.source->mType == second.source->mType) {
            const auto& earlier = first.sequence < second.sequence ? first : second;
            const auto& later = first.sequence < second.sequence ? second : first;
            getSelf().getLogger().info(
                "MagicStar same_transport_players tick={} transport={} first_sequence={} first_protocol={} second_sequence={} second_protocol={}",
                tick, static_cast<int>(first.source->mType), earlier.sequence, earlier.protocol, later.sequence, later.protocol);
            return;
        }
        const auto& rak = first.source->mType == Type::RakNet ? first : second;
        const auto& nether = first.source->mType == Type::NetherNet ? first : second;
        getSelf().getLogger().info(
            "MagicStar mixed_players tick={} raknet_sequence={} raknet_protocol={} nethernet_sequence={} nethernet_protocol={}",
            tick, rak.sequence, rak.protocol, nether.sequence, nether.protocol);
    } catch (...) {
        // An unavailable observation must never change admission or disconnect either player.
    }
}
#endif

void MagicStar::sampleLatestPositions(Level& level, std::uint64_t tick) noexcept {
    try {
        auto ready = [&] {
            return mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Active
                && mLatestLoginReady.load(std::memory_order_acquire)
                && mLatestStartGameReady.load(std::memory_order_acquire);
        };
#if MAGICSTAR_MANAGED_RAKNET_LAB
        const bool refreshOffhand = native::offhandTrialEnabled() &&
            mP2259BootstrapReady.load(std::memory_order_acquire) &&
            mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Active;
#else
        constexpr bool refreshOffhand = false;
#endif
#if defined(MAGICSTAR_SHARED_WORLD)
        constexpr bool observe120 = false; // Shared sessions consume the authenticated player event directly.
#else
        const bool observe120 = mP120BootstrapReady.load(std::memory_order_acquire) != 0;
#endif
        if (!ready() && !refreshOffhand && !observe120) return;
        auto pending = mLatestMovementProbeEnabled.load(std::memory_order_acquire)
            ? mLatestMovementProbe.pending(tick) : std::vector<MovementPositionProbe::Pending>{};
        level.forEachPlayer([&](Player& player) {
            if (player.getClientSubId() != SubClientId::PrimaryClient) { return true; }
            auto identity = sessionIdentity(player.getNetworkIdentifier());
#if MAGICSTAR_MANAGED_RAKNET_LAB
            if (refreshOffhand && player.getNetworkIdentifier().mType == NetworkIdentifier::Type::NetherNet)
                refreshP2259Inventory(identity, tick);
#endif
            if (observe120) {
                const auto session = mSessions.lookup(identity.ownerKey);
                if (session && session->connectionToken == identity.connectionToken &&
                    session->state == SessionState::Authenticated && P120ReadinessBit(session->protocol)) {
                    // #113 reaching the native receive queue does not prove BDS
                    // initialized the player. Only read the native actor on its
                    // level thread, and bind the result to the same StartGame.
                    const auto runtime = player.getRuntimeID().rawID;
                    const auto unique = player.hasUniqueID()
                        ? std::optional<std::int64_t>{player.getOrCreateUniqueID().rawID} : std::nullopt;
                    const bool initialized = player.isInWorld() && player.isPlayerInitialized();
                    std::uint64_t chatSequence = 0;
                    {
                        std::scoped_lock lock(mIngressMutex);
                        const auto match = mIngressConnections.findIdentity(identity);
                        if (auto* record = match.record;
                            IsLatestWorldProtocolReady(session->protocol) && record && IngressLedger::retain(match.address, *record) &&
                            record->protocol == session->protocol && record->loginState == LatestLoginState::Forwarded) {
                            const bool sameNativePlayer = initialized && unique &&
                                record->startGameRuntimeId == runtime && record->startGamePlayerUniqueId == unique;
                            if (sameNativePlayer) record->initialLoading.observeNativeInitialization();
                            if (UsesP662Bootstrap(record->protocol)) {
                                auto& phase = record->p662Bootstrap;
                                phase.nativeInitialized = sameNativePlayer && phase.spawnForwarded &&
                                    phase.localInitialisationForwarded && HasP662AuthenticatedWorldLocked(*record);
                            } else if (UsesP618Or622Bootstrap(record->protocol) ||
                                       UsesP630Bootstrap(record->protocol) || UsesP649Bootstrap(record->protocol)) {
                                record->p120Pre662Spawn.observeNativeInitialisation(
                                    sameNativePlayer && HasP120Pre662AuthenticatedWorldLocked(*record));
                            } else if (record->protocol == 671) {
                                record->p671NativeInitialized = sameNativePlayer && record->p671PlayerSpawnSent &&
                                    record->p671InitialisedForwarded && HasP671AuthenticatedWorldLocked(*record);
                            }
                            if (sameNativePlayer && !record->p120OlderChatIdentityObserved &&
                                HasP120OlderNativeChatWorldLocked(*record)) {
                                record->p120OlderChatIdentityObserved = true;
                                chatSequence = record->sequence;
                            }
                        }
                    }
                    // Read just this authenticated Player's native display
                    // claims on the level thread, not while holding ingress.
                    if (chatSequence != 0 && !player.isSimulated()) {
                        const auto& entity = player.getUserEntityIdentifier();
                        if (entity.mAuthenticationType != PlayerAuthenticationType::Full) return true;
                        const auto& trust = entity.mTrustedPlayerInfo.get();
                        auto chat = packet_adapters::MakeP120OlderChatIdentity(trust.XboxLiveName.get(), trust.Xuid.get());
                        if (!chat) return true;
                        const auto uuid = player.getUuid().asString();
                        std::scoped_lock lock(mIngressMutex);
                        const auto match = mIngressConnections.findIdentity(identity);
                        if (auto* record = match.record;
                            IsLatestWorldProtocolReady(session->protocol) && record && IngressLedger::retain(match.address, *record) &&
                            record->sequence == chatSequence && record->protocol == session->protocol &&
                            record->loginState == LatestLoginState::Forwarded &&
                            record->startGameRuntimeId == runtime && record->startGamePlayerUniqueId == unique &&
                            HasP120OlderNativeChatWorldLocked(*record) &&
                            record->authenticated_player && record->authenticated_player->uuid == uuid) {
                            record->p120OlderChatIdentity = std::move(chat);
                        }
                    }
                    return true;
                }
            }
            bool hasPending = false;
            for (auto const& sample : pending) {
                if (sample.ownerKey == identity.ownerKey && sample.connectionToken == identity.connectionToken) {
                    hasPending = true;
                    break;
                }
            }
            auto authenticated = [&] {
                auto session = mSessions.lookup(identity.ownerKey);
                return session && session->protocol == 1001 && session->connectionToken == identity.connectionToken
                    && session->state == SessionState::Authenticated;
            };
            if (!ready() || !authenticated()) { return true; }
            std::shared_ptr<BatchedNetworkPeer> selected;
            std::uint64_t sequence = 0;
            std::uint64_t runtimeId = 0;
            std::optional<std::uint64_t> loadingEndTick;
            bool initialPending = false;
            std::optional<IngressRecord::AttackHealth> attackHealth;
            {
                std::scoped_lock lock(mIngressMutex);
                const auto distinct = mIngressConnections.visitIdentity(
                    identity, [&](const BatchedNetworkPeer* peer, const IngressRecord& record) {
                        if (record.protocol != 1001 || record.loginState != LatestLoginState::Forwarded ||
                            !record.startGameForwarded || record.startGameRuntimeId == 0) return true;
                        auto retained = IngressLedger::retain(peer, record);
                        if (!retained) return true;
                        if (selected) return false;
                        selected = std::move(retained);
                        sequence = record.sequence;
                        runtimeId = record.startGameRuntimeId;
                        loadingEndTick = record.loadingEndTick;
                        initialPending = !record.initialPositionReported && loadingEndTick
                            && tick >= *loadingEndTick && tick - *loadingEndTick >= 2;
                        if (mLatestMovementProbeEnabled.load(std::memory_order_acquire) && record.attackHealth
                            && tick > record.attackHealth->tick) { attackHealth = record.attackHealth; }
                        return true;
                    });
                if (!distinct) return true;
            }
            if (!selected || (!initialPending && !hasPending && !attackHealth)
                || player.getRuntimeID().rawID != runtimeId) { return true; }

            std::optional<int> targetHealth;
            if (attackHealth && tick - attackHealth->tick <= 4) {
                auto target = level.getRuntimeEntity(ActorRuntimeID{attackHealth->runtimeId}, false);
                if (target && target->isInWorld() && target->hasUniqueID()
                    && target->getOrCreateUniqueID().rawID == attackHealth->uniqueId
                    && target->getDimensionId() == player.getDimensionId()) { targetHealth = target->getHealth(); }
            }

            auto position = player.getPosition();
            if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)
                || std::abs(position.x) > 30000000 || std::abs(position.y) > 30000000
                || std::abs(position.z) > 30000000) { return true; }
            auto sectionY = std::floor(static_cast<double>(position.y) / 16.0);
            if (sectionY < -127.0 || sectionY > 126.0) { return true; }
            auto currentIdentity = sessionIdentity(player.getNetworkIdentifier());
            if (player.getClientSubId() != SubClientId::PrimaryClient || player.getRuntimeID().rawID != runtimeId
                || currentIdentity.ownerKey != identity.ownerKey
                || currentIdentity.connectionToken != identity.connectionToken) { return true; }
            // Commit only against the same live ingress generation after native actor reads.
            std::scoped_lock lock(mIngressMutex);
            auto* bound = mIngressConnections.findPeer(selected.get());
            if (!bound || !ready() || !authenticated()) return true;
            auto& record = *bound;
            auto retained = IngressLedger::retain(selected.get(), record);
            if (!retained || !SameIngressPeer(retained, selected) || record.sequence != sequence
                || record.protocol != 1001 || record.loginState != LatestLoginState::Forwarded
                || !record.startGameForwarded || record.startGameRuntimeId != runtimeId
                || record.identity != identity) return true;
            if (initialPending && !record.initialPositionReported && record.loadingEndTick == loadingEndTick) {
                record.initialPositionReported = true;
                getSelf().getLogger().info(
                    "MagicStar p1001 initial_position status=position_sample connection={} tick={} x={} y={} z={}",
                    sequence, tick, position.x, position.y, position.z);
            }
            if (!mLatestMovementProbeEnabled.load(std::memory_order_acquire)) { return true; }
            if (attackHealth && record.attackHealth && record.attackHealth->tick == attackHealth->tick
                && record.attackHealth->runtimeId == attackHealth->runtimeId) {
                record.attackHealth.reset();
                if (targetHealth) {
                    getSelf().getLogger().info(
                        "MagicStar p1001 attack_probe status=health_sample connection={} sample={} tick={} before={} after={}",
                        sequence, record.attackObservations, tick, attackHealth->health, *targetHealth);
                }
            }
            for (auto const& sample : pending) {
                if (sample.ownerKey != identity.ownerKey || sample.connectionToken != identity.connectionToken) { continue; }
                if (mLatestMovementProbe.commit(sample, tick)) {
                    getSelf().getLogger().info(
                        "MagicStar p1001 movement_probe status=position_sample connection={} sample={} inputs={} tick={} x={} y={} z={}",
                        sequence, sample.sequence, sample.inputs, tick, position.x, position.y, position.z
                    );
                }
            }
            return true;
        });
    } catch (...) {
        mLatestMovementProbeEnabled.store(false, std::memory_order_release);
        mLatestMovementProbe.clear();
        getSelf().getLogger().warn("MagicStar p1001 movement_probe status=unavailable");
    }
}

#endif

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
LL_TYPE_INSTANCE_HOOK(
    LoginHook,
    ll::memory::HookPriority::High,
    ServerNetworkHandler,
    &ServerNetworkHandler::$handle,
    void,
    NetworkIdentifier const& source,
    std::shared_ptr<LoginPacket> packet
) {
    if (MagicStar::getInstance().processLogin(source, packet)) {
        origin(source, std::move(packet));
    }
}

LL_TYPE_INSTANCE_HOOK(
    StageProbeInboundHook,
    ll::memory::HookPriority::High,
    ServerNetworkHandler,
    &ServerNetworkHandler::$handle,
    void,
    NetworkIdentifier const& source,
    ClientToServerHandshakePacket const& packet
) {
    MagicStar::getInstance().recordStageDiagnostic(
        StageDiagnosticStage::ClientToServerHandshakeHandleUncorrelated
    );
    MagicStar::getInstance().recordStage("client_to_server_handshake_handle", source);
    origin(source, packet);
}

LL_TYPE_INSTANCE_HOOK(
    StageProbeSendHook,
    ll::memory::HookPriority::High,
    NetworkSystem,
    &NetworkSystem::send,
    void,
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId
) {
    auto id = packet.getId();
    if (id == MinecraftPacketIds::ServerToClientHandshake) {
        MagicStar::getInstance().recordStageDiagnostic(
            StageDiagnosticStage::ServerToClientHandshakeSendCallUncorrelated
        );
        MagicStar::getInstance().recordStage("server_to_client_handshake_send_call", source);
    }
    origin(source, packet, recipientSubId);
}

LL_TYPE_INSTANCE_HOOK(
    P1001OutboundSendHook,
    ll::memory::HookPriority::Normal,
    NetworkSystem,
    &NetworkSystem::send,
    void,
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId
) {
    auto& plugin = MagicStar::getInstance();
    auto id = packet.getId();
    if (id == MinecraftPacketIds::Respawn) { plugin.observeRespawnReady(source, packet, recipientSubId); }
    if (!plugin.shouldAdaptOutbound(id)) {
        origin(source, packet, recipientSubId);
        return;
    }
    auto disposition = plugin.outboundDisposition(source);
    if (disposition == P1001OutboundDisposition::PassOriginal) {
        origin(source, packet, recipientSubId);
        return;
    }
    if (disposition == P1001OutboundDisposition::Reject) {
        plugin.rejectP1001Outbound(source, recipientSubId);
        return;
    }
    if (id == MinecraftPacketIds::ClientCacheMissResponsePacket) {
        plugin.getSelf().getLogger().warn("MagicStar p1001 chunks status=cached_response_rejected");
        plugin.rejectP1001Outbound(source, recipientSubId);
        return;
    }

    std::optional<packet_adapters::P1001BodyPacket> converted;
    int reason = -1;
    try {
        BinaryStream canonicalStream;
        packet.write(canonicalStream);
        std::string convertedBody;
        bool success = false;
        if (id == MinecraftPacketIds::StartGame) {
            auto status = packet_adapters::convertP975StartGameToP1001(canonicalStream.mBuffer, convertedBody);
            reason = static_cast<int>(status);
            success = status == packet_adapters::StartGameConversionStatus::Converted;
        } else if (id == MinecraftPacketIds::FullChunkData || id == MinecraftPacketIds::SubChunkPacket) {
            auto status = id == MinecraftPacketIds::FullChunkData
                ? packet_adapters::validateUncachedLevelChunkBody(canonicalStream.mBuffer)
                : packet_adapters::validateUncachedSubChunkBody(canonicalStream.mBuffer);
            reason = static_cast<int>(status);
            success = status == packet_adapters::P1001ChunkDeliveryStatus::Uncached;
            if (success) { convertedBody = std::move(canonicalStream.mBuffer); }
        } else if (id == MinecraftPacketIds::InventorySlot) {
            success = packet_adapters::P1001InventorySlotView::read(canonicalStream.mBuffer).has_value();
            reason = success ? 0 : 1;
            if (success) { convertedBody = std::move(canonicalStream.mBuffer); }
        } else if (id == MinecraftPacketIds::ClientboundAttributeLayerSyncPacket) {
            auto status = packet_adapters::convertP975AttributeLayerBodyToP1001(canonicalStream.mBuffer, convertedBody);
            reason = static_cast<int>(status);
            success = status == packet_adapters::P1001AttributeLayerStatus::Converted;
        } else if (id == MinecraftPacketIds::GraphicsParameterOverridePacket) {
            auto status = packet_adapters::convertP975GraphicsBodyToP1001(canonicalStream.mBuffer, convertedBody);
            reason = static_cast<int>(status);
            success = status == packet_adapters::P1001GraphicsStatus::Converted;
        } else if (id == MinecraftPacketIds::BossEvent) {
            auto status = packet_adapters::convertP975BossBodyToP1001(canonicalStream.mBuffer, convertedBody);
            reason = static_cast<int>(status);
            success = status == packet_adapters::P1001BossStatus::Converted;
        } else if (id == MinecraftPacketIds::LevelSoundEvent) {
            std::size_t offset = 0;
            auto soundId = packet_adapters::wire::readVarUInt<std::uint32_t>(canonicalStream.mBuffer, offset);
            auto identity = soundId ? soundIdentityFromId(*soundId) : std::nullopt;
            auto status = identity
                ? packet_adapters::convertP975SoundBodyToP1001(canonicalStream.mBuffer, *identity, convertedBody)
                : packet_adapters::P1001SoundStatus::Unmapped;
            reason = static_cast<int>(status);
            success = status == packet_adapters::P1001SoundStatus::Converted;
        } else {
            auto kind = id == MinecraftPacketIds::InventoryContent
                ? packet_adapters::P1001InventoryPacket::InventoryContent
                : packet_adapters::P1001InventoryPacket::ArmorEquipment;
            auto status = packet_adapters::convertP975InventoryBodyToP1001(kind, canonicalStream.mBuffer, convertedBody);
            reason = static_cast<int>(status);
            success = status == packet_adapters::P1001InventoryStatus::Converted;
        }
        if (success) {
            if (id == MinecraftPacketIds::StartGame) {
                plugin.noteRespawnBinding(source, id, canonicalStream.mBuffer, recipientSubId);
            }
            converted.emplace(packet, std::move(convertedBody));
        }
    } catch (...) {
        // No partial body is sent when serialization or allocation fails.
        plugin.getSelf().getLogger().warn("MagicStar p1001 outbound status=conversion_exception");
    }
    if (!converted) {
        plugin.getSelf().getLogger().warn(
            "MagicStar p1001 outbound status=conversion_rejected packet={} reason={}", static_cast<int>(id), reason
        );
        plugin.rejectP1001Outbound(source, recipientSubId);
        return;
    }

    origin(source, *converted, recipientSubId);
    if (id != MinecraftPacketIds::FullChunkData && id != MinecraftPacketIds::SubChunkPacket
        && id != MinecraftPacketIds::InventorySlot && id != MinecraftPacketIds::ClientboundAttributeLayerSyncPacket) {
        plugin.getSelf().getLogger().info("MagicStar p1001 outbound status=forwarded packet={}", static_cast<int>(id));
    }
}

LL_TYPE_INSTANCE_HOOK(
    P1001BroadcastHook,
    ll::memory::HookPriority::Normal,
    NetworkSystem,
    &NetworkSystem::sendToMultiple,
    void,
    std::vector<NetworkIdentifierWithSubId> const& recipients,
    Packet const& packet
) {
    auto& plugin = MagicStar::getInstance();
    auto id = packet.getId();
    if (!plugin.shouldAdaptOutbound(id)) {
        origin(recipients, packet);
        return;
    }
    bool needsSplit = false;
    for (auto const& recipient : recipients) {
        if (plugin.outboundDisposition(recipient.id) != P1001OutboundDisposition::PassOriginal) {
            needsSplit = true;
            break;
        }
    }
    if (!needsSplit) {
        origin(recipients, packet);
        return;
    }
    struct OutboundRecipient {
        std::unique_ptr<NetworkIdentifier> id;
        SubClientId subClientId;
    };
    std::vector<OutboundRecipient> targets;
    try {
        // Sending/rejecting can reenter connection cleanup. Snapshot before per-client native calls.
        // Generated NetherNet copy members are unavailable; use supported native type constructors instead.
        targets.reserve(recipients.size());
        for (auto const& recipient : recipients) {
            auto id = snapshotOutboundIdentifier(recipient.id);
            if (!id) {
                plugin.getSelf().getLogger().warn("MagicStar p1001 outbound status=broadcast_snapshot_failed");
                return;
            }
            targets.push_back({std::move(id), recipient.subClientId});
        }
    } catch (...) {
        plugin.getSelf().getLogger().warn("MagicStar p1001 outbound status=broadcast_snapshot_failed");
        return;
    }
    for (auto const& recipient : targets) {
        send(*recipient.id, packet, recipient.subClientId);
    }
}

LL_TYPE_INSTANCE_HOOK(
    P1001InboundReceiveHook,
    ll::memory::HookPriority::Normal,
    NetworkConnection,
    &NetworkConnection::receivePacket,
    NetworkPeer::DataStatus,
    std::string& packetFrame,
    std::shared_ptr<std::chrono::steady_clock::time_point> const& timepoint
) {
    auto status = origin(packetFrame, timepoint);
    if (status != NetworkPeer::DataStatus::HasData) {
        return status;
    }
    try {
        if (MagicStar::getInstance().processP1001InboundFrame(mId.get(), packetFrame)) {
            return status;
        }
    } catch (...) {
        MagicStar::getInstance().getSelf().getLogger().warn(
            "MagicStar p1001 chunk_requests status=conversion_exception"
        );
    }
    packetFrame.clear();
    return NetworkPeer::DataStatus::BrokenData;
}

LL_TYPE_INSTANCE_HOOK(
    StageDiagnosticAuthHook,
    ll::memory::HookPriority::High,
    ServerNetworkHandler,
    &ServerNetworkHandler::$_onClientAsyncAuthorized,
    void,
    NetworkIdentifier const& source,
    ConnectionRequest const& request,
    PlayerAuthenticationInfo const& playerInfo,
    std::optional<MessToken> const& hostMessToken
) {
    MagicStar::getInstance().recordStageDiagnostic(
        StageDiagnosticStage::NativeAuthSuccessCallbackEntry
    );
    origin(source, request, playerInfo, hostMessToken);
}

LL_TYPE_INSTANCE_HOOK(
    StageDiagnosticValidationHook,
    ll::memory::HookPriority::High,
    ServerNetworkHandler,
    &ServerNetworkHandler::$_validateLoginPacket,
    std::optional<PlayerAuthenticationInfo>,
    NetworkIdentifier const& source,
    LoginPacket const& packet
) {
    MagicStar::getInstance().recordStageDiagnostic(
        StageDiagnosticStage::NativeLoginValidationEntry
    );
    return origin(source, packet);
}
#endif

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
namespace {

bool loginCanaryEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_LOGIN_CANARY",
        value.data(),
        static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_LOGIN_CANARY");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool stageProbeEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_STAGE_PROBE", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_STAGE_PROBE");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool startGameAdapterEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_START_GAME_ADAPTER", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_START_GAME_ADAPTER");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool chunkRequestAdapterEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_CHUNK_REQUEST_ADAPTER", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_CHUNK_REQUEST_ADAPTER");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool inventoryAdapterEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_INVENTORY_ADAPTER", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_INVENTORY_ADAPTER");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool soundAdapterEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_SOUND_ADAPTER", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_SOUND_ADAPTER");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool transactionAdapterEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_TRANSACTION_ADAPTER", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_TRANSACTION_ADAPTER");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool playerAuthInputAdapterEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_PLAYER_AUTH_INPUT_ADAPTER", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_PLAYER_AUTH_INPUT_ADAPTER");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool movementProbeEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_MOVEMENT_PROBE", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_MOVEMENT_PROBE");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool stageDiagnosticEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_STAGE_DIAGNOSTIC", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_STAGE_DIAGNOSTIC");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

StageDiagnosticFault stageDiagnosticFaultFromEnvironment() {
#    if defined(_WIN32)
    std::array<char, 36> value{};
    SetLastError(ERROR_SUCCESS);
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_STAGE_DIAGNOSTIC_FAULT",
        value.data(),
        static_cast<DWORD>(value.size())
    );
    if (length == 0) {
        return GetLastError() == ERROR_ENVVAR_NOT_FOUND ? StageDiagnosticFault::Unset
                                                       : StageDiagnosticFault::Invalid;
    }
    if (length >= value.size()) {
        return StageDiagnosticFault::Invalid;
    }
    std::string_view fault(value.data(), length);
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_STAGE_DIAGNOSTIC_FAULT");
    if (value == nullptr) {
        return StageDiagnosticFault::Unset;
    }
    std::string_view fault(value);
    if (fault.empty()) {
        return StageDiagnosticFault::Invalid;
    }
#    endif

    if (fault == "auth_hook_install_failure") {
        return StageDiagnosticFault::AuthHookInstallFailure;
    }
    if (fault == "validation_hook_install_failure") {
        return StageDiagnosticFault::ValidationHookInstallFailure;
    }
    if (fault == "player_connect_listener_unavailable") {
        return StageDiagnosticFault::PlayerConnectListenerUnavailable;
    }
    return StageDiagnosticFault::Invalid;
}

} // namespace

bool MagicStar::validateLoginCanaryAbi() {
    if (sizeof(LoginPacketPayload) != 16
        || offsetof(LoginPacketPayload, mClientNetworkVersion) != 0) {
        getSelf().getLogger().warn("MagicStar p1001 login canary stage=abi_rejected");
        return false;
    }
    try {
        auto native = MinecraftPackets::createPacket(MinecraftPacketIds::Login);
        if (!native || native->getId() != MinecraftPacketIds::Login) { return false; }
    } catch (...) { return false; }
    getSelf().getLogger().info("MagicStar p1001 login canary stage=native_login_factory_verified");
    return true;
}

P1001OutboundDisposition MagicStar::outboundDisposition(NetworkIdentifier const& source) {
    if (!mStartGameAdapterReady.load(std::memory_order_acquire)) {
        return P1001OutboundDisposition::PassOriginal;
    }
    auto identity = sessionIdentity(source);
    auto route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
    if (!route || route->protocol != kP1001Protocol) {
        return P1001OutboundDisposition::PassOriginal;
    }
    if (route->state != ProtocolRouteState::Routing) {
        return P1001OutboundDisposition::Reject;
    }
    return P1001OutboundDisposition::Convert;
}

bool MagicStar::shouldAdaptOutbound(MinecraftPacketIds id) const {
    return ((id == MinecraftPacketIds::StartGame || id == MinecraftPacketIds::BossEvent
             || id == MinecraftPacketIds::GraphicsParameterOverridePacket
             || id == MinecraftPacketIds::ClientboundAttributeLayerSyncPacket)
            && mStartGameAdapterReady.load(std::memory_order_acquire))
        || ((id == MinecraftPacketIds::FullChunkData || id == MinecraftPacketIds::SubChunkPacket
             || id == MinecraftPacketIds::ClientCacheMissResponsePacket)
            && mChunkRequestAdapterReady.load(std::memory_order_acquire))
        || ((id == MinecraftPacketIds::InventoryContent || id == MinecraftPacketIds::MobArmorEquipment
             || id == MinecraftPacketIds::InventorySlot)
            && mInventoryAdapterReady.load(std::memory_order_acquire))
        || (id == MinecraftPacketIds::LevelSoundEvent && mSoundAdapterReady.load(std::memory_order_acquire));
}

void MagicStar::verifyOutboundSnapshot(NetworkIdentifier const& source) {
    bool verified = false;
    {
        // Only one initial probe may decide readiness; a late failure must not revoke an admitted route's format.
        std::scoped_lock lock(mOutboundSnapshotMutex);
        if (!mLoginCanaryReady.load(std::memory_order_acquire)
            || !mStartGameAdapterReady.load(std::memory_order_acquire)
            || mOutboundSnapshotVerified.load(std::memory_order_acquire)) {
            return;
        }
        try {
            verified = static_cast<bool>(snapshotOutboundIdentifier(source));
        } catch (...) {}
        if (!mLoginCanaryReady.load(std::memory_order_acquire)
            || !mStartGameAdapterReady.load(std::memory_order_acquire)) {
            return;
        }
        if (verified) {
            mOutboundSnapshotVerified.store(true, std::memory_order_release);
        } else {
            mStartGameAdapterReady.store(false, std::memory_order_release);
            mInventoryAdapterReady.store(false, std::memory_order_release);
            mSoundAdapterReady.store(false, std::memory_order_release);
            mLoginCanaryReady.store(false, std::memory_order_release);
        }
    }
    if (verified) {
        getSelf().getLogger().info("MagicStar p1001 outbound status=recipient_snapshot_verified");
    } else {
        getSelf().getLogger().warn("MagicStar p1001 outbound status=recipient_snapshot_rejected");
    }
}

bool MagicStar::validateStartGameAdapterAbi() {
    try {
        // Native factory ownership avoids unavailable generated member destructors in the LL header.
        auto canonical = MinecraftPackets::createPacket(MinecraftPacketIds::StartGame);
        if (!canonical) {
            getSelf().getLogger().warn("MagicStar p1001 start_game status=native_contract_rejected");
            return false;
        }
        auto& startGame = static_cast<StartGamePacket&>(*canonical);
        startGame.mServerEnabledClientSideGeneration = false;
        startGame.mBlockNetworkIdsAreHashes = false;
        BinaryStream sequential;
        canonical->write(sequential);
        std::string rejected = "unchanged";
        if (packet_adapters::convertP975StartGameToP1001(sequential.mBuffer, rejected)
                != packet_adapters::StartGameConversionStatus::UnsupportedPalette || rejected != "unchanged") {
            return false;
        }
        startGame.mBlockNetworkIdsAreHashes = true;
        BinaryStream disabled;
        canonical->write(disabled);
        std::string disabledOutput;
        if (packet_adapters::convertP975StartGameToP1001(disabled.mBuffer, disabledOutput)
            == packet_adapters::StartGameConversionStatus::Converted) {
            startGame.mServerEnabledClientSideGeneration = true;
            BinaryStream enabled;
            canonical->write(enabled);
            std::string enabledOutput;
            if (enabled.mBuffer != disabled.mBuffer
                && packet_adapters::convertP975StartGameToP1001(enabled.mBuffer, enabledOutput)
                       == packet_adapters::StartGameConversionStatus::Converted
                && enabledOutput == disabledOutput) {
                return validateBlockStateHashAbi() && validateBiomeAdapterAbi()
                    && validateBossEventAdapterAbi() && validateGraphicsAdapterAbi() && validateAttributeLayerAdapterAbi();
            }
        }
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 start_game status=native_contract_rejected");
    return false;
}

bool MagicStar::validateBlockStateHashAbi() {
    try {
        unsigned propertyKinds = 0;
        for (auto name : {"minecraft:air", "minecraft:stone", "minecraft:oak_stairs", "minecraft:oak_log"}) {
            auto const& block = BlockTypeRegistry::get().getDefaultBlockState(HashedString{name});
            if (block.getTypeName() != name) { return false; }
            auto const& state = block.getSerializationId().mTags;
            auto nameTag = state.find("name");
            auto statesTag = state.find("states");
            if (nameTag == state.end() || statesTag == state.end()
                || !nameTag->second.hold(Tag::String) || !statesTag->second.hold(Tag::Compound)) { return false; }
            std::vector<packet_adapters::BlockStateHashProperty> properties;
            for (auto const& [key, value] : statesTag->second.get<CompoundTag>().mTags) {
                if (value.hold(Tag::Byte)) {
                    properties.push_back({key, static_cast<std::uint8_t>(value.get<ByteTag>().data)});
                    propertyKinds |= 1;
                } else if (value.hold(Tag::Int)) {
                    properties.push_back({key, static_cast<std::int32_t>(value.get<IntTag>().data)});
                    propertyKinds |= 2;
                } else if (value.hold(Tag::String)) {
                    properties.push_back({key, std::string_view(value.get<StringTag>())});
                    propertyKinds |= 4;
                } else { return false; }
            }
            auto hash = packet_adapters::blockStateNetworkHash(nameTag->second.get<StringTag>(), properties);
            if (!hash || *hash != block.computeRawSerializationIdHashForNetwork()
                || *hash != block.mSerializationIdHashForNetwork) { return false; }
        }
        if (propertyKinds != 7) { return false; }
        getSelf().getLogger().info("MagicStar p1001 blocks status=native_state_hash_contract_verified");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 blocks status=native_state_hash_contract_rejected");
    return false;
}

bool MagicStar::validateAttributeLayerAdapterAbi() {
    try {
        auto append32 = [](std::string& bytes, std::uint32_t value) {
            for (unsigned index = 0; index < 4; ++index) {
                bytes.push_back(static_cast<char>(value >> (index * 8)));
            }
        };
        auto text = [](std::string& bytes, std::string_view value) {
            packet_adapters::wire::appendVarUInt32(bytes, static_cast<std::uint32_t>(value.size()));
            bytes.append(value);
        };
        std::string settings;
        append32(settings, 7);
        append32(settings, std::bit_cast<std::uint32_t>(0.25f));
        settings.append("\x01\x01", 2);
        std::string named;
        text(named, "synthetic");
        named.push_back('\x02'); // Dimension 1, signed varint.
        std::vector<std::pair<std::string, std::string>> records;
        records.emplace_back(std::string("\0\0", 2), std::string("\0\0", 2));
        records.emplace_back(std::string(1, '\x01') + named + settings, std::string(1, '\x01') + named + settings);
        auto removal = std::string(1, '\x03') + named + std::string(1, '\x01');
        text(removal, "minecraft:synthetic");
        records.emplace_back(removal, removal);
        constexpr std::array<std::string_view, 8> boolOperations{
            "override", "alpha_blend", "and", "nand", "or", "nor", "xor", "xnor"
        };
        // The pinned native reader rewrites "minimum" to "multiply". Header enum
        // members alone cannot establish those two operations' native semantics.
        constexpr std::array<std::string_view, 5> floatOperations{
            "override", "alpha_blend", "add", "subtract", "multiply"
        };
        constexpr std::array<std::string_view, 5> colourOperations{
            "override", "alpha_blend", "add", "subtract", "multiply"
        };
        for (unsigned type = 0; type < 3; ++type) {
            auto operations = type == 0 ? std::span<std::string_view const>(boolOperations) : type == 1
                ? std::span<std::string_view const>(floatOperations) : std::span<std::string_view const>(colourOperations);
            for (std::size_t operation = 0; operation < operations.size(); ++operation) {
                for (unsigned transition = 0; transition < 2; ++transition) {
                    std::string attribute(1, static_cast<char>(type));
                    if (type == 0) { attribute.push_back('\x01'); }
                    else if (type == 1) { append32(attribute, std::bit_cast<std::uint32_t>(0.5f)); }
                    else {
                        for (std::uint32_t channel : {0U, 64U, 128U, 255U}) {
                            append32(attribute, channel);
                        }
                    }
                    text(attribute, operations[operation]);
                    auto targetAttribute = attribute;
                    if (type == 1) {
                        std::string limits(1, '\x01');
                        append32(limits, std::bit_cast<std::uint32_t>(-1.0f));
                        limits.push_back('\x01');
                        append32(limits, std::bit_cast<std::uint32_t>(1.0f));
                        attribute.append(limits);
                        targetAttribute.append(limits);
                    }
                    auto environment = [&](std::string const& value) {
                        std::string bytes;
                        text(bytes, "minecraft:synthetic");
                        bytes.push_back(static_cast<char>(transition));
                        if (transition) { bytes.append(value); }
                        bytes.append(value);
                        bytes.push_back(static_cast<char>(transition));
                        if (transition) { bytes.append(value); }
                        append32(bytes, transition ? 3 : 0);
                        append32(bytes, transition ? 9 : 0);
                        text(bytes, "linear");
                        return bytes;
                    };
                    auto nativeEnvironment = environment(attribute);
                    auto targetEnvironment = environment(targetAttribute) + std::string(5, '\0');
                    auto prefix = std::string(1, '\x02') + named + std::string(1, '\x01');
                    records.emplace_back(prefix + nativeEnvironment, prefix + targetEnvironment);
                    std::string layer("\0\x01", 2);
                    text(layer, "synthetic");
                    auto targetLayer = layer + std::string(1, '\0');
                    auto tail = std::string(1, '\x02') + settings + std::string(1, '\x01');
                    records.emplace_back(layer + tail + nativeEnvironment, targetLayer + tail + targetEnvironment);
                }
            }
        }
        auto initial = MinecraftPackets::createPacket(MinecraftPacketIds::ClientboundAttributeLayerSyncPacket);
        if (!initial) { return false; }
        BinaryStream initialBytes;
        initial->write(initialBytes);
        if (initialBytes.mBuffer != records.front().first) {
            getSelf().getLogger().warn("MagicStar p1001 attribute_layers status=native_default_rejected");
            return false;
        }
        for (std::size_t sample = 0; sample < records.size(); ++sample) {
            auto const& [source, target] = records[sample];
            auto native = MinecraftPackets::createPacket(MinecraftPacketIds::ClientboundAttributeLayerSyncPacket);
            ReadOnlyBinaryStream input(std::string_view(source), false);
            if (!native || !native->_read(input) || input.mHasOverflowed || input.mReadPointer != source.size()
                || static_cast<ClientboundAttributeLayerSyncPacket const&>(*native).mData.get().index()
                    != static_cast<unsigned char>(source.front())) {
                getSelf().getLogger().warn(
                    "MagicStar p1001 attribute_layers status=native_read_rejected case={} consumed={} bytes={} overflow={}",
                    sample, input.mReadPointer, source.size(), input.mHasOverflowed
                );
                return false;
            }
            BinaryStream rewritten;
            native->write(rewritten);
            std::string converted;
            auto status = packet_adapters::convertP975AttributeLayerBodyToP1001(rewritten.mBuffer, converted);
            if (rewritten.mBuffer != source || status != packet_adapters::P1001AttributeLayerStatus::Converted
                || converted != target) {
                getSelf().getLogger().warn(
                    "MagicStar p1001 attribute_layers status=native_roundtrip_rejected case={} native_match={} target_match={} conversion={}",
                    sample, rewritten.mBuffer == source, converted == target, static_cast<int>(status)
                );
                return false;
            }
        }
        getSelf().getLogger().info("MagicStar p1001 attribute_layers status=native_contract_verified cases={}", records.size());
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 attribute_layers status=native_contract_rejected");
    return false;
}

bool MagicStar::validateGraphicsAdapterAbi() {
    try {
        for (unsigned sample = 0; sample < 4; ++sample) {
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::GraphicsParameterOverridePacket);
            if (!packet || packet->getId() != MinecraftPacketIds::GraphicsParameterOverridePacket) { return false; }
            auto& graphics = static_cast<GraphicsOverrideParameterPacket&>(*packet);
            graphics.mKeyframes.get().clear();
            graphics.mFloatValue.get().reset();
            graphics.mVec3Value.get().reset();
            graphics.mBiomeID.get() = sample == 0 ? "" : "minecraft:synthetic";
            graphics.mParameterId = sample == 1 ? GraphicsOverrideParameterType::SkyZenithColor
                : sample == 3 ? GraphicsOverrideParameterType::SunColor : GraphicsOverrideParameterType::HorizonBlendMin;
            graphics.mResetParameter = sample == 0;
            std::string expected;
            if (sample == 1) {
                graphics.mKeyframes.get().emplace(2.5f, Vec3{1.25f, -3.5f, 4.75f});
                expected.append("\x01\x00\x00\x20\x40\x00\x00\xa0\x3f\x00\x00\x60\xc0\x00\x00\x98\x40", 17);
            } else { expected.push_back('\0'); }
            expected.push_back(sample == 2 ? '\x01' : '\0');
            if (sample == 2) {
                graphics.mFloatValue.get() = 0.5f;
                expected.append("\x00\x00\x00\x3f", 4);
            }
            expected.push_back(sample == 3 ? '\x01' : '\0');
            if (sample == 3) {
                graphics.mVec3Value.get() = Vec3{6, 7, 8};
                expected.append("\x00\x00\xc0\x40\x00\x00\xe0\x40\x00\x00\x00\x41", 12);
            }
            packet_adapters::wire::appendVarUInt32(expected, static_cast<std::uint32_t>(graphics.mBiomeID.get().size()));
            expected.append(graphics.mBiomeID.get());
            expected.push_back(static_cast<char>(graphics.mParameterId));
            expected.push_back(sample == 0 ? '\x01' : '\0');
            BinaryStream stream;
            packet->write(stream);
            if (stream.mBuffer != expected) {
                getSelf().getLogger().warn("MagicStar p1001 graphics status=native_write_contract_rejected");
                return false;
            }
            auto target = expected;
            target.insert(target.size() - 2, 1, '\0');
            std::string converted;
            if (packet_adapters::convertP975GraphicsBodyToP1001(expected, converted)
                    != packet_adapters::P1001GraphicsStatus::Converted || converted != target) { return false; }
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::GraphicsParameterOverridePacket);
            ReadOnlyBinaryStream input(std::string_view(expected), false);
            if (!decoded || !decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != expected.size()) {
                getSelf().getLogger().warn("MagicStar p1001 graphics status=native_read_contract_rejected");
                return false;
            }
            auto const& restored = static_cast<GraphicsOverrideParameterPacket const&>(*decoded);
            if (restored.mParameterId != graphics.mParameterId || restored.mResetParameter != graphics.mResetParameter
                || restored.mBiomeID.get() != graphics.mBiomeID.get()
                || restored.mKeyframes.get().size() != graphics.mKeyframes.get().size()
                || restored.mFloatValue.get() != graphics.mFloatValue.get()
                || restored.mVec3Value.get().has_value() != graphics.mVec3Value.get().has_value()) { return false; }
            BinaryStream roundtrip;
            decoded->write(roundtrip);
            if (roundtrip.mBuffer != expected) {
                getSelf().getLogger().warn("MagicStar p1001 graphics status=native_roundtrip_contract_rejected");
                return false;
            }
        }
        getSelf().getLogger().info("MagicStar p1001 graphics status=native_contract_verified");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 graphics status=native_contract_rejected");
    return false;
}

bool MagicStar::validateBossEventAdapterAbi() {
    try {
        for (unsigned type = 0; type <= 8; ++type) {
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::BossEvent);
            if (!packet || packet->getId() != MinecraftPacketIds::BossEvent) {
                return false;
            }
            auto& boss = static_cast<BossEventPacket&>(*packet);
            boss.mBossID.get().rawID = -7;
            boss.mPlayerID.get().rawID = 11;
            boss.mEventType = static_cast<BossEventUpdateType>(type);
            boss.mName.get().mUnredactedString = "synthetic";
            boss.mName.get().mRedactedString = "clean";
            boss.mHealthPercent = 0.25f;
            boss.mColor = BossBarColor::White;
            boss.mOverlay = BossBarOverlay::Notched12;
            boss.mDarkenScreen = static_cast<uchar>(boss.FLAG_DARKEN);
            boss.mCreateWorldFog = static_cast<uchar>(boss.FLAG_FOG);
            std::string expected("\x0d\x16", 2);
            expected.push_back(static_cast<char>(type));
            expected.append("\x09synthetic\x05" "clean", 16);
            expected.append("\x00\x00\x80\x3e\x07\x03", 6);
            BinaryStream stream;
            packet->write(stream);
            std::string legacy(1, '\x0d');
            std::optional<std::size_t> legacyVisualFlags;
            legacy.push_back(static_cast<char>(type));
            if (type == 0 || type == 5) { legacy.append(expected.substr(3, 16)); }
            if (type == 0 || type == 4) { legacy.append("\x00\x00\x80\x3e", 4); }
            if (type == 1 || type == 3 || type == 8) { legacy.push_back('\x16'); }
            if (type == 0 || type == 6) {
                legacyVisualFlags = legacy.size();
                legacy.append(2, '\0');
            }
            if (type == 0 || type == 6 || type == 7) { legacy.append("\x07\x03", 2); }
            if (legacyVisualFlags && stream.mBuffer.size() == legacy.size()) {
                // The removed visual word is intentionally opaque; verify its position/width, not obsolete semantics.
                legacy.replace(*legacyVisualFlags, 2, stream.mBuffer, *legacyVisualFlags, 2);
            }
            if (stream.mBuffer != legacy) {
                getSelf().getLogger().warn("MagicStar p1001 bosses status=native_layout_rejected type={}", type);
                return false;
            }
            std::string target(1, '\x0d');
            target.push_back(type == 1 || type == 3 || type == 8 ? '\x16' : '\0');
            target.push_back(static_cast<char>(type));
            if (type == 0 || type == 5) { target.append(expected.substr(3, 16)); }
            else { target.append(2, '\0'); }
            if (type == 0 || type == 4) { target.append("\x00\x00\x80\x3e", 4); }
            else { target.append(4, '\0'); }
            if (type == 0 || type == 6 || type == 7) { target.append("\x07\x03", 2); }
            else { target.append(2, '\0'); }
            std::string converted;
            if (packet_adapters::convertP975BossBodyToP1001(legacy, converted)
                    != packet_adapters::P1001BossStatus::Converted || converted != target) {
                return false;
            }
            auto frame = std::string(1, '\x4a') + converted;
            if (packet_adapters::validateP1001BossRecord(frame) != packet_adapters::P1001BossStatus::Valid) {
                return false;
            }
            if (type == 1 || type == 3 || type == 8) {
                auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::BossEvent);
                auto acknowledgement = std::string(1, '\x4a') + expected;
                if (packet_adapters::convertP1001BossAcknowledgementToP975(acknowledgement, converted)
                        != packet_adapters::P1001BossStatus::Converted
                    || converted != std::string(1, '\x4a') + legacy) { return false; }
                ReadOnlyBinaryStream input(std::string_view(converted).substr(1), false);
                if (!decoded || !decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != legacy.size()) {
                    getSelf().getLogger().warn("MagicStar p1001 bosses status=native_ack_contract_rejected");
                    return false;
                }
                auto const& restored = static_cast<BossEventPacket const&>(*decoded);
                if (restored.mBossID.get().rawID != -7 || restored.mPlayerID.get().rawID != 11
                    || restored.mEventType != static_cast<BossEventUpdateType>(type)) {
                    return false;
                }
            }
        }
        getSelf().getLogger().info("MagicStar p1001 bosses status=native_legacy_contract_verified");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 bosses status=native_contract_rejected");
    return false;
}

bool MagicStar::validateBiomeAdapterAbi() {
    try {
        std::string body("\x01\x00\x00\x2a\x00", 5);
        auto append32 = [&](std::uint32_t bits) {
            for (unsigned byte = 0; byte < 4; ++byte) {
                body.push_back(static_cast<char>((bits >> (byte * 8)) & 0xffU));
            }
        };
        for (float value : std::array{0.25f, 0.5f, 0.75f, 1.0f, 1.25f}) {
            append32(std::bit_cast<std::uint32_t>(value));
        }
        append32(0xff102030U);
        body.append("\x01\x01\x01\x01\x00\x01", 6); // Rain, tag index 1, chunk-generation presence.
        body.append(9, '\0');
        body.append("\x01\x01", 2); // Surface builder and material.
        for (unsigned material = 1; material <= 6; ++material) {
            append32(material);
        }
        body.append("\x01\x00\x01\x00\x00\x00\x00", 7);
        body.append("\x01\x00\x00\x01\x00\x01\x01", 7); // Subsurface builder with Mesa data.
        append32(7);
        append32(8);
        body.append("\x01\x00\x00\x00\x02", 5);
        for (std::string_view text : {"magicstar:synthetic", "synthetic_tag"}) {
            packet_adapters::wire::appendVarUInt32(body, static_cast<std::uint32_t>(text.size()));
            body.append(text);
        }
        auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::BiomeDefinitionList);
        if (!packet || packet->getId() != MinecraftPacketIds::BiomeDefinitionList) {
            return false;
        }
        ReadOnlyBinaryStream input(std::string_view(body), false);
        if (!packet->_read(input) || input.mHasOverflowed || input.mReadPointer != body.size()) {
            getSelf().getLogger().warn("MagicStar p1001 biomes status=native_read_contract_rejected");
            return false;
        }
        auto const& biomes = static_cast<BiomeDefinitionListPacket const&>(*packet);
        auto const& definitions = biomes.mBiomeData.get();
        auto const& strings = biomes.mStringList.get().mStrings.get();
        if (definitions.size() != 1 || !definitions.contains(0) || strings.size() != 2
            || strings[0] != "magicstar:synthetic" || strings[1] != "synthetic_tag") {
            return false;
        }
        auto const& biome = definitions.at(0);
        auto const& generation = biome.mChunkGenData.get();
        if (!biome.mRain || !biome.mTags.get() || biome.mTags.get()->mTags.get() != std::vector<ushort>{1}
            || !generation || !generation->mSurfaceBuilderData.get() || !generation->mSubsurfaceBuilderData.get()) {
            return false;
        }
        auto const& surface = *generation->mSurfaceBuilderData.get();
        auto const& subsurface = *generation->mSubsurfaceBuilderData.get();
        if (!surface.mSurfaceMaterials.get() || surface.mSurfaceMaterials.get()->mSeaFloorDepth != 6
            || !surface.mHasDefaultOverworldSurface || !surface.mHasFrozenOceanSurface
            || !subsurface.mHasSwampSurface || !subsurface.mHasTheEndSurface || !subsurface.mMesaSurface.get()
            || subsurface.mMesaSurface.get()->mClayMaterial != 7 || subsurface.mMesaSurface.get()->mHardClayMaterial != 8) {
            return false;
        }
        BinaryStream output;
        packet->write(output);
        if (output.mBuffer != body) {
            getSelf().getLogger().warn("MagicStar p1001 biomes status=native_write_contract_rejected");
            return false;
        }
        getSelf().getLogger().info("MagicStar p1001 biomes status=native_builder_contract_verified");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 biomes status=native_contract_rejected");
    return false;
}

bool MagicStar::validateChunkRequestAdapterAbi() {
    try {
        SubChunkRequestPacket canonical;
        canonical.mDimensionType.get() = DimensionType{0};
        canonical.mCenterPos.get() = SubChunkPos{3, -2, 5};
        canonical.mRequestCount = 2;
        canonical.mArePositionsAbsolute = false;
        auto& offsets = canonical.mSubChunkPosOffsets.get();
        offsets.resize(2);
        offsets[0].mX = 1; offsets[0].mY = -1; offsets[0].mZ = 0;
        offsets[1].mX = -2; offsets[1].mY = 0; offsets[1].mZ = 3;
        BinaryStream stream;
        canonical.write(stream);
        // Distinguish the native field order, signed varints and uint32 count using artificial values.
        constexpr std::string_view expected("\x00\x06\x03\x0a\x02\x00\x00\x00\x01\xff\x00\xfe\x00\x03", 14);
        if (stream.mBuffer == expected) {
            return validateClientCacheAdapterAbi() && validatePredictionAdapterAbi() && validateDiagnosticsAdapterAbi()
                && validateChunkDeliveryAbi();
        }
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 chunk_requests status=native_contract_rejected");
    return false;
}

bool MagicStar::validateChunkDeliveryAbi() {
    try {
        for (unsigned enabled = 0; enabled < 2; ++enabled) {
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::ClientCacheStatus);
            if (!packet || packet->getId() != MinecraftPacketIds::ClientCacheStatus) { return false; }
            auto& cache = static_cast<ClientCacheStatusPacket&>(*packet);
            cache.mEnabled = enabled != 0;
            BinaryStream output;
            packet->write(output);
            std::string expected(1, static_cast<char>(enabled));
            if (output.mBuffer != expected) { return false; }
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::ClientCacheStatus);
            if (!decoded || decoded->getId() != MinecraftPacketIds::ClientCacheStatus) { return false; }
            ReadOnlyBinaryStream input(std::string_view(expected), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != expected.size()
                || static_cast<ClientCacheStatusPacket const&>(*decoded).mEnabled != (enabled != 0)) { return false; }
            std::string frame;
            packet_adapters::wire::appendVarUInt32(frame, 129U | (1U << 10) | (2U << 12));
            frame.append(expected);
            std::string converted = "unchanged";
            auto status = packet_adapters::convertP1001InboundPacket(frame, converted);
            if (enabled == 0) {
                if (status != packet_adapters::P1001InboundStatus::Unchanged || converted != "unchanged") { return false; }
            } else {
                frame.back() = '\0';
                if (status != packet_adapters::P1001InboundStatus::Converted || converted != frame) { return false; }
            }
        }
        for (unsigned sample = 0; sample < 4; ++sample) {
            std::string expected("\x06\x0a\x00", 3);
            packet_adapters::wire::appendVarUInt32(expected, sample == 2 ? 0xfffffffeU : sample == 3 ? 0xffffffffU : sample * 2U);
            if (sample == 2) { expected.append("\x05\x00", 2); }
            expected.append("\x00\x03xyz", 5);
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::FullChunkData);
            if (!packet || packet->getId() != MinecraftPacketIds::FullChunkData) { return false; }
            ReadOnlyBinaryStream input(std::string_view(expected), false);
            if (!packet->_read(input) || input.mHasOverflowed || input.mReadPointer != expected.size()) {
                getSelf().getLogger().warn("MagicStar p1001 chunks status=native_level_read_rejected"); return false;
            }
            BinaryStream output;
            packet->write(output);
            if (output.mBuffer != expected || packet_adapters::validateUncachedLevelChunkBody(expected)
                    != packet_adapters::P1001ChunkDeliveryStatus::Uncached) {
                getSelf().getLogger().warn("MagicStar p1001 chunks status=native_level_write_rejected"); return false;
            }
        }
        for (unsigned sample = 0; sample < 5; ++sample) {
            std::string expected("\x00\x00\x06\x03\x0a\x01\x00\x00\x00\x01\xff\x00", 12);
            expected.push_back(sample == 0 ? '\x06' : sample == 1 ? '\x01' : '\x02');
            if (sample == 1) {
                auto const& air = BlockTypeRegistry::get().getDefaultBlockState(HashedString{"minecraft:air"});
                std::string payload("\x09\x01\xfd\x01", 4);
                auto id = static_cast<std::uint32_t>(air.getRuntimeId());
                packet_adapters::wire::appendVarUInt32(payload, (id << 1) ^ (0U - (id >> 31)));
                packet_adapters::wire::appendVarUInt32(expected, static_cast<std::uint32_t>(payload.size()));
                expected.append(payload);
            } else { expected.push_back('\0'); }
            for (unsigned map = 0; map < 2; ++map) {
                auto type = sample == 2 ? 1U : sample == 3 ? map + 2U : sample == 4 ? (map == 0 ? 1U : 4U) : 0U;
                expected.push_back(static_cast<char>(type));
                if (type == 1) {
                    for (unsigned column = 0; column < 256; ++column) {
                        expected.push_back(static_cast<char>(column + map));
                    }
                }
            }
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::SubChunkPacket);
            if (!packet || packet->getId() != MinecraftPacketIds::SubChunkPacket) { return false; }
            ReadOnlyBinaryStream input(std::string_view(expected), false);
            if (!packet->_read(input) || input.mHasOverflowed || input.mReadPointer != expected.size()) {
                getSelf().getLogger().warn("MagicStar p1001 chunks status=native_subchunk_read_rejected"); return false;
            }
            BinaryStream output;
            packet->write(output);
            if (output.mBuffer != expected || packet_adapters::validateUncachedSubChunkBody(expected)
                    != packet_adapters::P1001ChunkDeliveryStatus::Uncached) {
                getSelf().getLogger().warn("MagicStar p1001 chunks status=native_subchunk_write_rejected"); return false;
            }
        }
        if (!validateSubChunkStorageAbi()) { return false; }
        getSelf().getLogger().info("MagicStar p1001 chunks status=native_uncached_contract_verified");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 chunks status=native_uncached_contract_rejected");
    return false;
}

bool MagicStar::validateSubChunkStorageAbi() {
    try {
        std::vector<Block const*> blocks;
        std::size_t hashMatches = 0;
        std::uint32_t storageWidths = 0;
        std::size_t voxels = 0;
        for (auto name : {"minecraft:air", "minecraft:stone", "minecraft:dirt", "minecraft:grass_block",
                          "minecraft:oak_log", "minecraft:oak_stairs", "minecraft:glass", "minecraft:water",
                          "minecraft:lava", "minecraft:sand", "minecraft:gravel", "minecraft:bedrock",
                          "minecraft:obsidian", "minecraft:coal_ore", "minecraft:iron_ore", "minecraft:gold_ore",
                          "minecraft:diamond_ore", "minecraft:redstone_ore"}) {
            auto const& block = BlockTypeRegistry::get().getDefaultBlockState(HashedString{name});
            if (block.getTypeName() != name) { return false; }
            blocks.push_back(&block);
            if (block.getRuntimeId() == block.mSerializationIdHashForNetwork) { ++hashMatches; }
        }
        for (unsigned sample = 0; sample < 5; ++sample) {
            SpinLockImpl lock;
            SubChunk subchunk(blocks[sample == 1 ? 1 : 0], false, false, lock, -4);
            if (sample >= 2) {
                auto count = sample == 4 ? blocks.size() : sample == 3 ? 6U : 3U;
                for (std::size_t index = 1; index < count; ++index) {
                    subchunk.setBlock(static_cast<ushort>(index * 17), *blocks[index]);
                }
                subchunk.setBlock(4095, *blocks[4]);
            }
            if (sample == 4) { subchunk.setExtraBlock(31, *blocks[7]); }
            auto bytes = subchunk.recalculateHashAndSerialize(true);
            auto view = packet_adapters::NetworkSubChunkView::readPrefix(bytes);
            if (!view || view->absoluteY() != -4 || view->consumedBytes() != bytes.size()) {
                getSelf().getLogger().warn("MagicStar p1001 chunk_storage status=native_prefix_rejected"); return false;
            }
            if ((sample != 0 && view->layerCount() < 1) || (sample == 4 && view->layerCount() != 2)) { return false; }
            for (std::size_t layer = 0; layer < view->layerCount(); ++layer) {
                storageWidths |= 1U << *view->bitsPerBlock(layer);
                for (ushort position = 0; position < 4096; ++position) {
                    auto const& block = layer == 0 ? subchunk.getBlock(position) : subchunk.getExtraBlock(position);
                    if (view->blockNetworkId(layer, position) != std::optional<std::uint32_t>{block.getRuntimeId()}) {
                        getSelf().getLogger().warn("MagicStar p1001 chunk_storage status=native_id_rejected"); return false;
                    }
                    ++voxels;
                }
            }
        }
        auto level = ll::service::getLevel();
        auto paletteType = level ? static_cast<int>(level->getBlockPalette().getPaletteType()) : -1;
        getSelf().getLogger().info(
            "MagicStar p1001 chunk_storage status=native_network_contract_verified samples=5 storage_width_mask={} voxels={} palette_type={} sampled_hash_matches={}/{}",
            storageWidths, voxels, paletteType, hashMatches, blocks.size()
        );
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 chunk_storage status=native_contract_rejected");
    return false;
}

bool MagicStar::validateClientCacheAdapterAbi() {
    try {
        auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::ClientCacheBlobStatusPacket);
        if (packet && packet->getId() == MinecraftPacketIds::ClientCacheBlobStatusPacket) {
            auto& cache = static_cast<ClientCacheBlobStatusPacket&>(*packet);
            cache.mMissingIds.get() = {0x0807060504030201ULL};
            cache.mFoundIds.get() = {0x1817161514131211ULL};
            BinaryStream stream;
            packet->write(stream);
            constexpr std::string_view expected(
                "\x01\x01\x01\x02\x03\x04\x05\x06\x07\x08\x11\x12\x13\x14\x15\x16\x17\x18", 18
            );
            if (stream.mBuffer == expected) {
                return true;
            }
        }
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 chunk_requests status=cache_contract_rejected");
    return false;
}

bool MagicStar::validatePredictionAdapterAbi() {
    try {
        for (unsigned sample = 0; sample < 2; ++sample) {
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::ClientMovementPredictionSyncPacket);
            if (!packet || packet->getId() != MinecraftPacketIds::ClientMovementPredictionSyncPacket) {
                return false;
            }
            auto& prediction = static_cast<ClientMovementPredictionSyncPacket&>(*packet);
            prediction.mActorDataFlag.get().mValue = {};
            prediction.mActorDataFlag.get().mValue.set(129, sample != 0);
            prediction.mActorBoundingBox.get().mValue = {1, 2, 3};
            auto& attributes = prediction.mMovementAttributes.get();
            attributes.mMovementSpeed.get() = 4;
            attributes.mUnderwaterMovementSpeed.get() = 5;
            attributes.mLavaMovementSpeed.get() = 6;
            attributes.mJumpStrength.get() = 7;
            attributes.mHealth.get() = 8;
            attributes.mHunger.get() = 9;
            attributes.mFrictionModifier.get() = 10;
            attributes.mBounciness.get() = 11;
            attributes.mAirDragModifier.get() = 12;
            prediction.mActorID.get().rawID = -7;
            prediction.mIsFlying = true;
            std::string expected;
            if (sample == 0) {
                expected.push_back('\0');
            } else {
                expected.append(18, '\x80');
                expected.push_back('\x08');
            }
            for (float value = 1; value <= 12; value += 1) {
                auto bits = std::bit_cast<std::uint32_t>(value);
                for (unsigned byte = 0; byte < 4; ++byte) {
                    expected.push_back(static_cast<char>((bits >> (byte * 8)) & 0xffU));
                }
            }
            expected.append("\x0d\x01", 2);
            BinaryStream stream;
            packet->write(stream);
            if (stream.mBuffer != expected
                || packet_adapters::validateP1001PredictionFrame(std::string("\xc2\x02", 2) + expected)
                       != packet_adapters::P1001PredictionStatus::Valid) {
                getSelf().getLogger().warn("MagicStar p1001 prediction status=native_contract_rejected");
                return false;
            }
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::ClientMovementPredictionSyncPacket);
            if (!decoded || decoded->getId() != MinecraftPacketIds::ClientMovementPredictionSyncPacket) {
                return false;
            }
            ReadOnlyBinaryStream input(std::string_view(expected), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != expected.size()) {
                getSelf().getLogger().warn("MagicStar p1001 prediction status=native_read_contract_rejected");
                return false;
            }
            auto const& restored = static_cast<ClientMovementPredictionSyncPacket const&>(*decoded);
            auto const& restoredAttributes = restored.mMovementAttributes.get();
            if (restored.mActorDataFlag.get().mValue.test(129) != (sample != 0)
                || restored.mActorID.get().rawID != -7 || !restored.mIsFlying
                || restoredAttributes.mFrictionModifier.get() != std::optional<float>{10}
                || restoredAttributes.mBounciness.get() != std::optional<float>{11}
                || restoredAttributes.mAirDragModifier.get() != std::optional<float>{12}) {
                return false;
            }
        }
        getSelf().getLogger().info("MagicStar p1001 prediction status=native_extended_contract_verified");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 prediction status=native_contract_rejected");
    return false;
}

bool MagicStar::validateDiagnosticsAdapterAbi() {
    try {
        for (unsigned sample = 0; sample < 2; ++sample) {
            std::string expected;
            auto appendFixed = [&](std::uint64_t value, unsigned width) {
                for (unsigned byte = 0; byte < width; ++byte) {
                    expected.push_back(static_cast<char>((value >> (byte * 8)) & 0xffU));
                }
            };
            auto appendString = [&](std::string_view text) {
                packet_adapters::wire::appendVarUInt32(expected, static_cast<std::uint32_t>(text.size()));
                expected.append(text);
            };
            for (float value = 1; value <= 9; value += 1) { appendFixed(std::bit_cast<std::uint32_t>(value), 4); }
            packet_adapters::wire::appendVarUInt32(expected, sample * 2);
            for (unsigned counter = 0; counter < sample * 2; ++counter) {
                expected.push_back(static_cast<char>(counter + 1));
                appendFixed(0x0807060504030201ULL + counter, 8);
            }
            packet_adapters::wire::appendVarUInt32(expected, sample);
            if (sample != 0) {
                appendString("entity timing"); appendString("minecraft:pig");
                appendFixed(0x1817161514131211ULL, 8); expected.push_back('\x35');
            }
            packet_adapters::wire::appendVarUInt32(expected, sample);
            if (sample != 0) {
                appendString("system timing"); appendFixed(0x2827262524232221ULL, 8);
                appendFixed(0x3837363534333231ULL, 8); expected.push_back('\x49');
            }
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::ServerboundDiagnosticsPacket);
            if (!packet || packet->getId() != MinecraftPacketIds::ServerboundDiagnosticsPacket) { return false; }
            ReadOnlyBinaryStream input(std::string_view(expected), false);
            if (!packet->_read(input) || input.mHasOverflowed || input.mReadPointer != expected.size()) {
                getSelf().getLogger().warn("MagicStar p1001 diagnostics status=native_read_contract_rejected");
                return false;
            }
            BinaryStream stream;
            packet->write(stream);
            if (stream.mBuffer != expected) {
                getSelf().getLogger().warn("MagicStar p1001 diagnostics status=native_write_contract_rejected");
                return false;
            }
            std::string header;
            packet_adapters::wire::appendVarUInt32(header, 315U | (1U << 10) | (2U << 12));
            std::string client = header + expected;
            client.push_back(static_cast<char>(sample));
            if (sample != 0) {
                client.append("\x05scope\x02  ", 9);
                for (unsigned byte = 0; byte < 24; ++byte) { client.push_back(static_cast<char>(byte + 1)); }
            }
            std::string converted;
            if (packet_adapters::convertP1001DiagnosticsFrameToP975(client, converted)
                    != packet_adapters::P1001DiagnosticsStatus::Converted || converted != header + expected) {
                return false;
            }
        }
        getSelf().getLogger().info("MagicStar p1001 diagnostics status=native_prefix_contract_verified");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 diagnostics status=native_contract_rejected");
    return false;
}

bool MagicStar::validateInventoryAdapterAbi() {
    try {
        for (auto [id, kind] : std::array{
                 std::pair{MinecraftPacketIds::InventoryContent, packet_adapters::P1001InventoryPacket::InventoryContent},
                 std::pair{MinecraftPacketIds::MobArmorEquipment, packet_adapters::P1001InventoryPacket::ArmorEquipment}}) {
            auto canonical = MinecraftPackets::createPacket(id);
            if (!canonical || canonical->getId() != id) {
                getSelf().getLogger().warn("MagicStar p1001 inventory status=native_contract_rejected");
                return false;
            }
            BinaryStream stream;
            canonical->write(stream);
            std::string converted;
            if (packet_adapters::convertP975InventoryBodyToP1001(kind, stream.mBuffer, converted)
                != packet_adapters::P1001InventoryStatus::Converted) {
                getSelf().getLogger().warn("MagicStar p1001 inventory status=native_contract_rejected");
                return false;
            }
        }
        return validateNonAirItemAdapterAbi() && validateInventorySlotAbi();
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 inventory status=native_contract_rejected");
    return false;
}

bool MagicStar::validateInventorySlotAbi() {
    try {
        struct Sample { std::string_view name; int count; int auxiliary; };
        for (auto sample : std::array{Sample{"minecraft:air", 0, 0}, Sample{"minecraft:stone", 3, 0},
                                     Sample{"minecraft:diamond_sword", 1, 7}, Sample{"minecraft:shield", 1, 0}}) {
            std::unique_ptr<ItemStackBase> owned(new ItemStack(sample.name, sample.count, sample.auxiliary, nullptr));
            auto const& stack = static_cast<ItemStack const&>(*owned);
            for (int netId : {0, 17}) {
                if (owned->isNull() && netId != 0) { continue; }
                for (unsigned envelope = 0; envelope < 2; ++envelope) {
                    auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::InventorySlot);
                    if (!packet || packet->getId() != MinecraftPacketIds::InventorySlot) { return false; }
                    auto& slot = static_cast<InventorySlotPacket&>(*packet);
                    static_cast<InventorySlotPacketPayload&>(slot) = InventorySlotPacketPayload(static_cast<ContainerID>(0), 129, stack);
                    slot.mItem.get().mIncludeNetIds = true;
                    slot.mItem.get().mNetIdVariant.get() = ItemStackNetId{netId};
                    slot.mFullContainerName.get().reset();
                    slot.mStorageItem.get().reset();
                    if (envelope != 0) {
                        auto& container = slot.mFullContainerName.get().emplace();
                        container.mName = static_cast<ContainerEnumName>(7);
                        container.mDynamicId.get() = 0x01020304U;
                        auto& storage = slot.mStorageItem.get().emplace(stack);
                        storage.mIncludeNetIds = true;
                        storage.mNetIdVariant.get() = ItemStackNetId{netId};
                    }
                    BinaryStream output;
                    packet->write(output);
                    auto parsed = packet_adapters::P1001InventorySlotView::read(output.mBuffer);
                    auto matches = [&](packet_adapters::ModernSlotItemView const& item, NetworkItemStackDescriptor const& descriptor) {
                        return item.id == owned->getId() && item.count == descriptor.mStackSize
                            // Empty descriptor auxiliary values are sentinels; the wire uses canonical air metadata.
                            && item.metadata == (owned->isNull() ? 0U : static_cast<std::uint32_t>(static_cast<std::int32_t>(descriptor.getAuxValue())))
                            && item.stackId.value_or(0) == netId && item.blockId == descriptor.mBlockRuntimeId
                            && item.extra == descriptor.mUserDataBuffer.get();
                    };
                    if (!parsed || parsed->window != 0 || parsed->slot != 129 || !matches(parsed->item, slot.mItem.get())
                        || parsed->container.has_value() != (envelope != 0) || parsed->storage.has_value() != (envelope != 0)) {
                        unsigned fields = 0;
                        if (parsed) {
                            fields |= parsed->item.id == owned->getId() ? 1U : 0U;
                            fields |= parsed->item.count == slot.mItem.get().mStackSize ? 2U : 0U;
                            fields |= parsed->item.metadata == (owned->isNull() ? 0U : static_cast<std::uint32_t>(static_cast<std::int32_t>(slot.mItem.get().getAuxValue()))) ? 4U : 0U;
                            fields |= parsed->item.stackId.value_or(0) == netId ? 8U : 0U;
                            fields |= parsed->item.blockId == slot.mItem.get().mBlockRuntimeId ? 16U : 0U;
                            fields |= parsed->item.extra == slot.mItem.get().mUserDataBuffer.get() ? 32U : 0U;
                        }
                        getSelf().getLogger().warn("MagicStar p1001 inventory_slot status=native_fields_rejected sample={} net={} envelope={} bytes={} parsed={} fields={}", sample.name, netId, envelope, output.mBuffer.size(), parsed.has_value(), fields); return false;
                    }
                    if (envelope != 0 && (parsed->container->name != 7 || parsed->container->dynamicId != std::optional<std::uint32_t>{0x01020304U}
                        || !matches(*parsed->storage, *slot.mStorageItem.get()))) { return false; }
                    auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::InventorySlot);
                    if (!decoded || decoded->getId() != MinecraftPacketIds::InventorySlot) { return false; }
                    ReadOnlyBinaryStream input(std::string_view(output.mBuffer), false);
                    if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != output.mBuffer.size()) { return false; }
                    BinaryStream roundtrip;
                    decoded->write(roundtrip);
                    if (roundtrip.mBuffer != output.mBuffer) { return false; }
                }
            }
        }
        getSelf().getLogger().info("MagicStar p1001 inventory_slot status=native_modern_contract_verified samples=14");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 inventory_slot status=native_contract_rejected");
    return false;
}

bool MagicStar::validateNonAirItemAdapterAbi() {
    try {
        struct ItemSample { std::string_view name; int count; int auxiliary; };
        auto append16 = [](std::string& bytes, std::uint32_t value) {
            bytes.push_back(static_cast<char>(value & 0xffU));
            bytes.push_back(static_cast<char>((value >> 8) & 0xffU));
        };
        auto appendSigned = [](std::string& bytes, std::uint32_t bits) {
            packet_adapters::wire::appendVarUInt32(bytes, (bits << 1) ^ (0U - (bits >> 31)));
        };
        for (auto sample : std::array{ItemSample{"minecraft:stone", 3, 0},
                                     ItemSample{"minecraft:diamond_sword", 1, 7},
                                     ItemSample{"minecraft:shield", 1, 0}}) {
            // Base virtual ownership keeps destruction in the native object implementation.
            std::unique_ptr<ItemStackBase> item(new ItemStack(sample.name, sample.count, sample.auxiliary, nullptr));
            if (item->isNull() || item->getId() == 0) {
                getSelf().getLogger().warn("MagicStar p1001 items status=named_contract_unavailable");
                return false;
            }
            auto const& stack = static_cast<ItemStack const&>(*item);
            for (int netId : {0, 17}) {
                auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::InventoryContent);
                if (!packet || packet->getId() != MinecraftPacketIds::InventoryContent) {
                    return false;
                }
                auto& inventory = static_cast<InventoryContentPacket&>(*packet);
                inventory.mInventoryId = static_cast<ContainerID>(0);
                inventory.mFullContainerName.get().mName = static_cast<ContainerEnumName>(0);
                inventory.mFullContainerName.get().mDynamicId.get().reset();
                inventory.mSlots.get().emplace_back(stack);
                auto& descriptor = inventory.mSlots.get().front();
                descriptor.mIncludeNetIds = netId != 0;
                descriptor.mNetIdVariant.get() = ItemStackNetId{netId};
                auto idBits = static_cast<std::uint32_t>(static_cast<std::int32_t>(item->getId()));
                auto metadata = static_cast<std::uint32_t>(static_cast<std::int32_t>(descriptor.getAuxValue()));
                auto count = static_cast<std::uint32_t>(descriptor.mStackSize);
                auto block = descriptor.mBlockRuntimeId;
                auto const& extra = descriptor.mUserDataBuffer.get();
                std::string prefix;
                appendSigned(prefix, idBits);
                append16(prefix, count);
                packet_adapters::wire::appendVarUInt32(prefix, metadata);
                // InventoryContent emits the stack-ID field even for the explicit zero-ID control.
                prefix.push_back('\x01');
                std::string suffix;
                appendSigned(suffix, block);
                packet_adapters::wire::appendVarUInt32(suffix, static_cast<std::uint32_t>(extra.size()));
                suffix.append(extra);
                std::string canonicalItem = prefix;
                appendSigned(canonicalItem, static_cast<std::uint32_t>(netId));
                canonicalItem.append(suffix);
                BinaryStream nativeInventory;
                packet->write(nativeInventory);
                if (nativeInventory.mBuffer.size() < 5 || nativeInventory.mBuffer.substr(0, 2) != std::string("\x00\x01", 2)
                    || nativeInventory.mBuffer.substr(nativeInventory.mBuffer.size() - 3) != std::string(3, '\0')) {
                    getSelf().getLogger().warn("MagicStar p1001 items status=native_inventory_envelope_rejected");
                    return false;
                }
                auto nativeItem = std::string_view(nativeInventory.mBuffer).substr(2, nativeInventory.mBuffer.size() - 5);
                if (nativeItem != canonicalItem) {
                    getSelf().getLogger().warn("MagicStar p1001 items status=native_inventory_prefix_rejected");
                    return false;
                }
                if (nativeInventory.mBuffer != std::string("\x00\x01", 2) + canonicalItem + std::string(3, '\0')) {
                    getSelf().getLogger().warn("MagicStar p1001 items status=native_inventory_contract_rejected");
                    return false;
                }
                std::string clientItem;
                append16(clientItem, idBits);
                append16(clientItem, count);
                packet_adapters::wire::appendVarUInt32(clientItem, metadata);
                clientItem.push_back('\x01');
                clientItem.push_back('\0');
                appendSigned(clientItem, static_cast<std::uint32_t>(netId));
                packet_adapters::wire::appendVarUInt32(clientItem, block);
                packet_adapters::wire::appendVarUInt32(clientItem, static_cast<std::uint32_t>(extra.size()));
                clientItem.append(extra);
                std::string converted;
                if (packet_adapters::convertP975InventoryBodyToP1001(
                        packet_adapters::P1001InventoryPacket::InventoryContent, nativeInventory.mBuffer, converted)
                        != packet_adapters::P1001InventoryStatus::Converted
                    || converted != std::string("\x00\x01", 2) + clientItem + std::string(10, '\0')) {
                    return false;
                }
                std::string clientTransaction("\x1e\x00\x00\x01\x00\x01\x01\x00\x01\x01\x00\x01\x00\x00", 14);
                clientTransaction.append(clientItem);
                clientTransaction.append(clientItem);
                if (packet_adapters::convertP1001TransactionFrameToP975(clientTransaction, converted)
                        != packet_adapters::P1001TransactionStatus::Converted
                    || converted != std::string("\x1e\x00\x00\x01\x00\x00\x00", 7) + canonicalItem + canonicalItem) {
                    return false;
                }
                auto transaction = MinecraftPackets::createPacket(MinecraftPacketIds::InventoryTransaction);
                if (!transaction || transaction->getId() != MinecraftPacketIds::InventoryTransaction) {
                    return false;
                }
                auto& decoded = static_cast<InventoryTransactionPacket&>(*transaction);
                decoded.mIsClientSide = true;
                ReadOnlyBinaryStream input(std::string_view(converted).substr(1), false);
                if (!transaction->_read(input) || input.mHasOverflowed || input.mReadPointer != converted.size() - 1
                    || !decoded.mTransaction) {
                    getSelf().getLogger().warn("MagicStar p1001 items status=native_transaction_read_rejected");
                    return false;
                }
                auto const& actions = decoded.mTransaction->mTransaction.get().mActions.get();
                if (actions.size() != 1 || actions.begin()->second.size() != 1) {
                    return false;
                }
                auto const& restored = actions.begin()->second.front().mFromItemDescriptor.get();
                auto const* restoredNetId = restored.tryGetServerNetId();
                if (restored.getId() != item->getId() || restored.mStackSize != count
                    || restored.getAuxValue() != descriptor.getAuxValue() || restored.mBlockRuntimeId != block
                    || restored.mUserDataBuffer.get() != extra
                    || restored.mNetIdVariant.get().isValid() != descriptor.mNetIdVariant.get().isValid()
                    || (netId != 0 && (!restoredNetId || restoredNetId->mRawId != netId))) {
                    getSelf().getLogger().warn("MagicStar p1001 items status=native_transaction_values_rejected");
                    return false;
                }
            }
        }
        getSelf().getLogger().info("MagicStar p1001 items status=native_nonair_contract_verified");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 items status=native_nonair_contract_rejected");
    return false;
}

bool MagicStar::validateSoundAdapterAbi() {
    try {
        auto identity = soundIdentityFromId(2);
        auto reverse = soundIdentityFromName("step");
        auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::LevelSoundEvent);
        if (identity && identity->name == "step" && reverse && reverse->canonicalId == 2
            && packet && packet->getId() == MinecraftPacketIds::LevelSoundEvent) {
            auto& sound = static_cast<LevelSoundEventPacket&>(*packet);
            sound.mEventId = SharedTypes::Legacy::LevelSoundEvent::Step;
            sound.mPos.get() = Vec3{1.25f, 2.5f, -3.75f};
            sound.mData = -7;
            sound.mActorIdentifier.get() = "minecraft:player";
            sound.mActor.get().rawID = 0x0807060504030201LL;
            sound.mIsBaby = true;
            sound.mIsGlobal = false;
            sound.mFireAtPosition.get() = Vec3{4, 5, 6};
            BinaryStream stream;
            packet->write(stream);
            constexpr std::string_view expected(
                "\x02\x00\x00\xa0\x3f\x00\x00\x20\x40\x00\x00\x70\xc0\x0d\x10"
                "minecraft:player\x01\x00\x01\x02\x03\x04\x05\x06\x07\x08\x01"
                "\x00\x00\x80\x40\x00\x00\xa0\x40\x00\x00\xc0\x40", 54
            );
            std::string converted;
            std::string roundtrip;
            if (stream.mBuffer == expected
                && packet_adapters::convertP975SoundBodyToP1001(stream.mBuffer, *identity, converted)
                    == packet_adapters::P1001SoundStatus::Converted
                && packet_adapters::convertP1001SoundFrameToP975(std::string(1, '\x7b') + converted, *reverse, roundtrip)
                    == packet_adapters::P1001SoundStatus::Converted
                && roundtrip == std::string(1, '\x7b') + stream.mBuffer) {
                return true;
            }
        }
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 sound status=native_contract_rejected");
    return false;
}

bool MagicStar::validateTransactionAdapterAbi() {
    try {
        auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::InventoryTransaction);
        if (packet && packet->getId() == MinecraftPacketIds::InventoryTransaction) {
            auto& transaction = static_cast<InventoryTransactionPacket&>(*packet);
            transaction.mIsClientSide = true;
            transaction.mLegacyRequestId.get().mRawId = 0;
            transaction.mLegacySetItemSlots.get().clear();
            transaction.mTransaction = ComplexInventoryTransaction::fromType(
                ComplexInventoryTransaction::Type::NormalTransaction
            );
            if (transaction.mTransaction.get()) {
                BinaryStream stream;
                packet->write(stream);
                if (stream.mBuffer == std::string(3, '\0')) {
                    transaction.mLegacyRequestId.get().mRawId = -2;
                    transaction.mLegacySetItemSlots.get().push_back({static_cast<ContainerEnumName>(0), {2, 5}});
                    BinaryStream legacy;
                    packet->write(legacy);
                    constexpr std::string_view expected("\x03\x01\x00\x02\x02\x05\x00\x00", 8);
                    if (legacy.mBuffer != expected) {
                        getSelf().getLogger().warn("MagicStar p1001 transactions status=legacy_contract_rejected");
                        return false;
                    }
                    transaction.mLegacyRequestId.get().mRawId = 0;
                    transaction.mLegacySetItemSlots.get().clear();
                    for (int request : std::array{1, -1, -3, -2147483647 - 1}) {
                        transaction.mLegacyRequestId.get().mRawId = request;
                        BinaryStream requestStream;
                        packet->write(requestStream);
                        std::string requestBody;
                        auto bits = static_cast<std::uint32_t>(request);
                        packet_adapters::wire::appendVarUInt32(requestBody, (bits << 1) ^ (0U - (bits >> 31)));
                        bool nativeLegacy = request < -1 && (request & 1) == 0;
                        requestBody.append(nativeLegacy ? 3 : 2, '\0');
                        if (requestStream.mBuffer != requestBody) {
                            getSelf().getLogger().warn("MagicStar p1001 transactions status=request_contract_rejected");
                            return false;
                        }
                    }
                    transaction.mLegacyRequestId.get().mRawId = 0;
                    constexpr std::string_view positions(
                        "\x00\x00\x80\x3f\x00\x00\x00\x40\x00\x00\x40\x40"
                        "\x00\x00\x80\x40\x00\x00\xa0\x40\x00\x00\xc0\x40", 24
                    );
                    for (unsigned type = 0; type <= 4; ++type) {
                        transaction.mTransaction = ComplexInventoryTransaction::fromType(
                            static_cast<ComplexInventoryTransaction::Type>(type)
                        );
                        if (!transaction.mTransaction) {
                            return false;
                        }
                        std::string client("\x1e\x00\x00\x01", 4);
                        client.push_back(static_cast<char>(type));
                        client.append("\x01\x00", 2);
                        if (type == 2) {
                            auto& use = static_cast<ItemUseInventoryTransaction&>(*transaction.mTransaction);
                            use.mActionType = ItemUseInventoryTransaction::ActionType::UseAsAttack;
                            use.mTriggerType = ItemUseInventoryTransaction::TriggerType::SimulationTick;
                            use.mPos.get() = BlockPos{3, 2, 5};
                            use.mFace = 255;
                            use.mSlot = -1;
                            use.mFromPos.get() = Vec3{1, 2, 3};
                            use.mClickPos.get() = Vec3{4, 5, 6};
                            use.mTargetBlockId = 64;
                            use.mClientPredictedResult = ItemUseInventoryTransaction::PredictedResult::Success;
                            use.mClientCooldownState = ItemUseInventoryTransaction::ClientCooldownState::On;
                            client.append("\x06\x02\x06\x04\x0a\xff\x01", 7);
                            client.append(8, '\0');
                            client.append(positions);
                            client.append("\x40\x01\x01", 3);
                        } else if (type == 3) {
                            auto& use = static_cast<ItemUseOnActorInventoryTransaction&>(*transaction.mTransaction);
                            use.mRuntimeId.get() = ActorRuntimeID{321};
                            use.mActionType = ItemUseOnActorInventoryTransaction::ActionType::Attack;
                            use.mSlot = -1;
                            use.mFromPos.get() = Vec3{1, 2, 3};
                            use.mHitPos.get() = Vec3{4, 5, 6};
                            client.append("\xc1\x02\x02\x01", 4);
                            client.append(8, '\0');
                            client.append(positions);
                        } else if (type == 4) {
                            auto& release = static_cast<ItemReleaseInventoryTransaction&>(*transaction.mTransaction);
                            release.mActionType = ItemReleaseInventoryTransaction::ActionType::Release;
                            release.mSlot = -1;
                            release.mFromPos.get() = Vec3{1, 2, 3};
                            client.append("\x00\x01", 2);
                            client.append(8, '\0');
                            client.append(positions.substr(0, 12));
                        }
                        BinaryStream subtype;
                        packet->write(subtype);
                        std::string converted;
                        if (packet_adapters::convertP1001TransactionFrameToP975(client, converted)
                                != packet_adapters::P1001TransactionStatus::Converted
                            || converted != std::string(1, '\x1e') + subtype.mBuffer) {
                            getSelf().getLogger().warn(
                                "MagicStar p1001 transactions status=subtype_contract_rejected type={}", type
                            );
                            return false;
                        }
                    }
                    return validateNonAirItemAdapterAbi();
                }
            }
        }
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 transactions status=native_contract_rejected");
    return false;
}

bool MagicStar::validatePlayerAuthInputAdapterAbi() {
    try {
        for (unsigned sample = 0; sample < 5; ++sample) {
            bool hasInteraction = sample > 0 && sample < 4;
            std::string client("\x90\x01", 2);
            client.append(32, '\0');
            if (sample == 0) {
                client.push_back('\0');
            } else if (sample == 1) {
                client.append("\x80\x80\x80\x80\x40", 5);
            } else if (sample == 2) {
                client.append("\x80\x80\x80\x80\xc0\x80\x80\x80\x80\x02", 10);
            } else if (sample == 3) {
                client.append("\x80\x80\x80\x80\xc0\x01", 6);
            } else {
                client.append("\x80\x80\x80\x80\x80\x80\x08", 7);
            }
            client.append("\x01\x00\x01", 3);
            client.append(8, '\0');
            client.push_back('\x01');
            client.append(12, '\0');
            if (hasInteraction) {
                client.append("\x03\x01\x00\x02\x02\x05\x00\x03\x02\x06\x04\x0a\xfe\x03\x01", 15);
                client.append(8, '\0');
                client.append(
                    "\x00\x00\x80\x3f\x00\x00\x00\x40\x00\x00\x40\x40"
                    "\x00\x00\x80\x40\x00\x00\xa0\x40\x00\x00\xc0\x40", 24
                );
                client.append("\x40\x01\x01", 3);
            }
            if (sample == 3) {
                client.push_back('\0'); // Empty unchanged block-action list.
            } else if (sample == 4) {
                client.append(8, '\0');
                client.push_back('\x01');
            }
            client.append(28, '\0');
            std::string canonical;
            auto status = packet_adapters::convertP1001PlayerAuthInputFrameToP975(client, canonical);
            if (!hasInteraction && status == packet_adapters::P1001TransactionStatus::Unchanged) {
                canonical = client;
            } else if (status != packet_adapters::P1001TransactionStatus::Converted) {
                return false;
            }
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::PlayerAuthInputPacket);
            if (!packet || packet->getId() != MinecraftPacketIds::PlayerAuthInputPacket) {
                return false;
            }
            ReadOnlyBinaryStream input(std::string_view(canonical).substr(2), false);
            if (!packet->_read(input) || input.mHasOverflowed || input.mReadPointer != canonical.size() - 2) {
                getSelf().getLogger().warn("MagicStar p1001 player_input status=native_read_contract_rejected");
                return false;
            }
            auto& movement = static_cast<PlayerAuthInputPacket&>(*packet);
            if (movement.getInput(PlayerAuthInputPacket::InputData::PerformItemInteraction) != hasInteraction
                || movement.getInput(PlayerAuthInputPacket::InputData::SneakCurrentRaw) != (sample == 2)) {
                return false;
            }
            if (hasInteraction) {
                auto const* interaction = movement.mItemUseTransaction.get();
                if (!interaction || interaction->mID.get().mRawId != -2
                    || interaction->mTransaction.get().mActionType != ItemUseInventoryTransaction::ActionType::UseAsAttack
                    || interaction->mTransaction.get().mFace != 255 || interaction->mTransaction.get().mSlot != -1) {
                    return false;
                }
            }
            BinaryStream roundtrip;
            packet->write(roundtrip);
            if (roundtrip.mBuffer != std::string_view(canonical).substr(2)) {
                getSelf().getLogger().warn("MagicStar p1001 player_input status=native_write_contract_rejected");
                return false;
            }
        }
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 player_input status=native_contract_rejected");
    return false;
}

void MagicStar::noteRespawnBinding(
    NetworkIdentifier const& source, MinecraftPacketIds id, std::string_view body, SubClientId recipientSubId
) noexcept {
    if (!mRespawnBindingReady.load(std::memory_order_acquire)
        || !mMovementProbeEnabled.load(std::memory_order_acquire)
        || recipientSubId != SubClientId::PrimaryClient) { return; }
    try {
        if (id != MinecraftPacketIds::StartGame && id != MinecraftPacketIds::Respawn) { return; }
        auto identity = sessionIdentity(source);
        auto route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
        if (!route || route->protocol != kP1001Protocol || route->state != ProtocolRouteState::Routing) { return; }
        {
            std::scoped_lock lock(mRespawnBindingMutex);
            auto entry = mRespawnBindings.find(identity.ownerKey);
            if (entry != mRespawnBindings.end()
                && (entry->second.connectionToken != identity.connectionToken || entry->second.reported
                    || (id == MinecraftPacketIds::StartGame ? entry->second.startGame.has_value()
                                                          : entry->second.ready.has_value()))) { return; }
            if (entry == mRespawnBindings.end() && mRespawnBindings.size() >= 128) { return; }
        }
        auto decoded = readRespawnBindingSample(id, body);
        if (!decoded) { return; }
        auto const& sample = *decoded;
        // Close removes the route before taking this mutex; disable clears after publishing false.
        // Recheck inside the lock so an in-flight serializer cannot recreate cleared connection state.
        std::scoped_lock lock(mRespawnBindingMutex);
        route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
        if (!mMovementProbeEnabled.load(std::memory_order_acquire) || !route
            || route->protocol != kP1001Protocol || route->state != ProtocolRouteState::Routing) { return; }
        auto entry = mRespawnBindings.find(identity.ownerKey);
        if (entry == mRespawnBindings.end()) {
            if (mRespawnBindings.size() >= 128) { return; }
            RespawnBindingRecord record;
            record.connectionToken = identity.connectionToken;
            record.sequence = ++mRespawnBindingSequence;
            entry = mRespawnBindings.emplace(identity.ownerKey, std::move(record)).first;
        }
        auto& record = entry->second;
        if (record.connectionToken != identity.connectionToken || record.reported) { return; }
        auto& slot = id == MinecraftPacketIds::StartGame ? record.startGame : record.ready;
        if (!slot) { slot = sample; }
    } catch (...) {
        // An unavailable observation must not affect the original send or its conversion policy.
    }
}


void MagicStar::sampleRespawnBindings(Level& level) noexcept {
    if (!mRespawnBindingReady.load(std::memory_order_acquire) || !mMovementProbeEnabled.load(std::memory_order_acquire)) { return; }
    try {
        struct PendingBinding { SessionIdentity identity; RespawnBindingRecord record; };
        std::vector<PendingBinding> pending;
        {
            std::scoped_lock lock(mRespawnBindingMutex);
            for (auto const& [owner, record] : mRespawnBindings) {
                if (!record.reported && record.startGame && record.ready) {
                    pending.push_back({{owner, record.connectionToken}, record});
                }
            }
        }
        if (pending.empty()) { return; }
        level.forEachPlayer([&](Player& player) {
            if (player.getClientSubId() != SubClientId::PrimaryClient) { return true; }
            auto identity = sessionIdentity(player.getNetworkIdentifier());
            for (auto const& sample : pending) {
                if (sample.identity.ownerKey != identity.ownerKey
                    || sample.identity.connectionToken != identity.connectionToken) { continue; }
                auto route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
                auto session = mSessions.lookup(identity.ownerKey);
                if (!route || route->protocol != kP1001Protocol || route->state != ProtocolRouteState::Routing
                    || !session || session->connectionToken != identity.connectionToken
                    || session->protocol != kP1001Protocol || session->state != SessionState::Authenticated) { continue; }
                // Actor access is confined to this level callback, outside all probe locks.
                auto runtimeId = player.getRuntimeID().rawID;
                auto position = player.getPosition();
                std::array<float, 3> playerPosition{position.x, position.y, position.z};
                {
                    std::scoped_lock lock(mRespawnBindingMutex);
                    auto entry = mRespawnBindings.find(identity.ownerKey);
                    route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
                    session = mSessions.lookup(identity.ownerKey);
                    if (!mMovementProbeEnabled.load(std::memory_order_acquire) || entry == mRespawnBindings.end()
                        || entry->second.connectionToken != identity.connectionToken
                        || entry->second.sequence != sample.record.sequence || entry->second.reported
                        || !route || route->protocol != kP1001Protocol || route->state != ProtocolRouteState::Routing
                        || !session || session->connectionToken != identity.connectionToken
                        || session->protocol != kP1001Protocol || session->state != SessionState::Authenticated) { continue; }
                    entry->second.reported = true;
                    entry->second.startGame.reset();
                    entry->second.ready.reset();
                }
                // Fixed categories only. A tombstone prevents later Ready packets from repeating this report.
                auto const& start = *sample.record.startGame;
                auto const& ready = *sample.record.ready;
                getSelf().getLogger().info(
                    "MagicStar p1001 respawn_binding status=correlated sample={} startgame_owner_match={} "
                    "respawn_owner_zero={} respawn_owner_match={} state_ready=1 startgame_requestable={} "
                    "respawn_requestable={} player_requestable={} startgame_respawn_relation={} "
                    "startgame_player_relation={} respawn_player_relation={}",
                    sample.record.sequence, runtimeId != 0 && start.runtimeId == runtimeId,
                    ready.runtimeId == 0, runtimeId != 0 && ready.runtimeId == runtimeId,
                    bindingPositionRequestable(start.position), bindingPositionRequestable(ready.position),
                    bindingPositionRequestable(playerPosition), bindingPositionRelation(start.position, ready.position),
                    bindingPositionRelation(start.position, playerPosition), bindingPositionRelation(ready.position, playerPosition)
                );
            }
            return true;
        });
    } catch (...) {
        // Lack of a report is unobserved, not a successful binding or a reason to broaden hooks.
    }
}

void MagicStar::clearRespawnBindings() {
    std::scoped_lock lock(mRespawnBindingMutex);
    mRespawnBindings.clear();
}

void MagicStar::eraseRespawnBinding(SessionIdentity const& identity) {
    std::scoped_lock lock(mRespawnBindingMutex);
    auto entry = mRespawnBindings.find(identity.ownerKey);
    if (entry != mRespawnBindings.end() && entry->second.connectionToken == identity.connectionToken) {
        mRespawnBindings.erase(entry);
    }
}

bool MagicStar::validateRespawnBindingAbi() {
    auto rejected = [&](char const* phase, int mode) {
        getSelf().getLogger().warn("MagicStar p1001 respawn_binding status=contract_rejected phase={} mode={}", phase, mode);
        return false;
    };
    try {
        for (auto state : {0U, 1U, 2U}) {
            for (auto runtime : {std::uint64_t{0}, std::uint64_t{300}, UINT64_MAX}) {
                std::string expected("\x00\x00\xa0\x3f\x00\x00\x20\x40\x00\x00\x70\xc0", 12);
                expected.push_back(static_cast<char>(state));
                auto value = runtime;
                while (value >= 128) {
                    expected.push_back(static_cast<char>((value & 127U) | 128U));
                    value >>= 7;
                }
                expected.push_back(static_cast<char>(value));
                auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::Respawn);
                if (!packet || packet->getId() != MinecraftPacketIds::Respawn) { return rejected("factory", -1); }
                auto mode = static_cast<int>(packet->getSerializationMode());
                if (packet->getSerializationMode() != SerializationMode::ManualOnly
                    && packet->getSerializationMode() != SerializationMode::SideBySideLogOnMismatch) {
                    return rejected("mode", mode);
                }
                ReadOnlyBinaryStream input(std::string_view(expected), false);
                if (!packet->_read(input) || input.mHasOverflowed || input.mReadPointer != expected.size()) {
                    return rejected("read", mode);
                }
                BinaryStream first;
                BinaryStream second;
                packet->write(first);
                packet->write(second);
                if (first.mBuffer != expected || second.mBuffer != expected) { return rejected("write", mode); }
                auto decoded = readRespawnBindingSample(MinecraftPacketIds::Respawn, expected);
                if ((state == 1) != decoded.has_value()) { return rejected("parse_state", mode); }
                if (decoded && (decoded->runtimeId != runtime
                    || decoded->position != std::array<float, 3>{1.25F, 2.5F, -3.75F})) { return rejected("parse_fields", mode); }
            }
        }
        return true;
    } catch (...) { return rejected("exception", -1); }
}

bool MagicStar::validateInitialLoadingAbi() {
    int mode = -1;
    auto rejected = [&](char const* phase) {
        getSelf().getLogger().warn("MagicStar p1001 loading_end_contract status=contract_rejected phase={} mode={}", phase, mode);
        return false;
    };
    try {
        constexpr std::array<std::string_view, 3> bodies{
            std::string_view("\x04\x00", 2),
            std::string_view("\x04\x01\x00\x00\x00\x00", 6),
            std::string_view("\x04\x01\x2c\x01\x00\x00", 6),
        };
        for (auto expected : bodies) {
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::ServerboundLoadingScreenPacket);
            if (!packet) { return rejected("factory"); }
            mode = static_cast<int>(packet->getSerializationMode());
            if (packet->getId() != MinecraftPacketIds::ServerboundLoadingScreenPacket) { return rejected("id"); }
            ReadOnlyBinaryStream input(expected, false);
            if (!packet->_read(input) || input.mHasOverflowed || input.mReadPointer != expected.size()) {
                return rejected("read");
            }
            BinaryStream first;
            BinaryStream second;
            packet->write(first);
            packet->write(second);
            if (first.mBuffer != expected || second.mBuffer != expected) { return rejected("write"); }
            getSelf().getLogger().info("MagicStar p1001 loading_end_contract status=sample_verified mode={}", mode);
        }
        return true;
    } catch (...) { return rejected("exception"); }
}

void MagicStar::observeRespawnReady(
    NetworkIdentifier const& source, Packet const& packet, SubClientId recipientSubId
) noexcept {
    if (!mRespawnBindingReady.load(std::memory_order_acquire)
        || !mMovementProbeEnabled.load(std::memory_order_acquire)
        || recipientSubId != SubClientId::PrimaryClient) { return; }
    try {
        auto identity = sessionIdentity(source);
        auto route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
        if (!route || route->protocol != kP1001Protocol || route->state != ProtocolRouteState::Routing) { return; }
        {
            std::scoped_lock lock(mRespawnBindingMutex);
            auto entry = mRespawnBindings.find(identity.ownerKey);
            if (entry != mRespawnBindings.end()
                && (entry->second.connectionToken != identity.connectionToken || entry->second.reported
                    || entry->second.ready.has_value())) { return; }
            if (entry == mRespawnBindings.end() && mRespawnBindings.size() >= 128) { return; }
        }
        static thread_local bool observing = false;
        if (observing || (packet.getSerializationMode() != SerializationMode::ManualOnly
                          && packet.getSerializationMode() != SerializationMode::SideBySideLogOnMismatch)) { return; }
        observing = true;
        struct ResetObservation { bool& active; ~ResetObservation() { active = false; } } reset{observing};
        BinaryStream stream;
        packet.write(stream);
        noteRespawnBinding(source, MinecraftPacketIds::Respawn, stream.mBuffer, recipientSubId);
    } catch (...) {
        // Probe failure never changes whether the original packet is forwarded.
    }
}

void MagicStar::noteMovementInput(SessionIdentity const& identity) {
    if (!mMovementProbeEnabled.load(std::memory_order_acquire)) { return; }
    try {
        auto session = mSessions.lookup(identity.ownerKey);
        if (!session || session->connectionToken != identity.connectionToken || session->protocol != kP1001Protocol
            || session->state != SessionState::Authenticated) { return; }
        (void)mMovementProbe.noteInput(identity.ownerKey, identity.connectionToken,
                                     mMovementProbeTick.load(std::memory_order_relaxed));
        // A close/disable can intervene after the authenticated lookup. Do not
        // recreate a closed probe record or replace a newer connection's metadata.
        auto route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
        if (!mMovementProbeEnabled.load(std::memory_order_acquire) || !route || route->protocol != kP1001Protocol
            || route->state != ProtocolRouteState::Routing) {
            mMovementProbe.erase(identity.ownerKey, identity.connectionToken);
            eraseRespawnBinding(identity);
        }
    } catch (...) {
        // Diagnostics must not change whether native input is forwarded.
        mMovementProbeEnabled.store(false, std::memory_order_release);
        mMovementProbe.clear();
        clearRespawnBindings();
    }
}

void MagicStar::sampleMovementPositions(Level& level) {
    if (!mMovementProbeEnabled.load(std::memory_order_acquire)) { return; }
    auto tick = mMovementProbeTick.fetch_add(1, std::memory_order_relaxed) + 1;
    try {
        auto pending = mMovementProbe.pending(tick);
        if (pending.empty()) { return; }
        level.forEachPlayer([&](Player& player) {
            auto identity = sessionIdentity(player.getNetworkIdentifier());
            for (auto const& sample : pending) {
                if (sample.ownerKey != identity.ownerKey || sample.connectionToken != identity.connectionToken) { continue; }
                auto route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
                auto session = mSessions.lookup(identity.ownerKey);
                if (!route || route->protocol != kP1001Protocol || route->state != ProtocolRouteState::Routing
                    || !session || session->connectionToken != identity.connectionToken
                    || session->state != SessionState::Authenticated) { continue; }
                auto position = player.getPosition();
                if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)
                    || std::abs(position.x) > 30000000 || std::abs(position.y) > 30000000
                    || std::abs(position.z) > 30000000) { continue; }
                if (mMovementProbe.commit(sample, tick)) {
                    // The sequence identifies only this temporary probe, never the player or network address.
                    getSelf().getLogger().info(
                        "MagicStar p1001 movement_probe status=position_sample sample={} inputs={} tick={} x={} y={} z={}",
                        sample.sequence, sample.inputs, tick, position.x, position.y, position.z
                    );
                }
            }
            return true;
        });
    } catch (...) {
        mMovementProbeEnabled.store(false, std::memory_order_release);
        mMovementProbe.clear();
        clearRespawnBindings();
        getSelf().getLogger().warn("MagicStar p1001 movement_probe status=unavailable");
    }
}

bool MagicStar::processP1001InboundFrame(NetworkIdentifier const& source, std::string& packetFrame) {
    if (!mLoginCanaryReady.load(std::memory_order_acquire)) { return true; }
    // This fixed request contains no credentials and establishes the plaintext
    // packet boundary before an owned Login may be prepared.
    if (!mInboundBoundaryObserved.load(std::memory_order_relaxed) && packetFrame.size() == 6
        && static_cast<std::uint8_t>(packetFrame[0]) == 0xc1 && packetFrame[1] == 1) {
        std::uint32_t protocol = 0;
        for (std::size_t index = 2; index < 6; ++index) {
            protocol = (protocol << 8) | static_cast<std::uint8_t>(packetFrame[index]);
        }
        if ((protocol == kCanonicalProtocol || protocol == kP1001Protocol)
            && !mInboundBoundaryObserved.exchange(true, std::memory_order_relaxed)) {
            getSelf().getLogger().info("MagicStar p1001 login canary stage=plaintext_frame_verified");
        }
    }
    auto identity = sessionIdentity(source);
    auto route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
    if (!route || route->protocol != kP1001Protocol) { return true; }
    if (route->state == ProtocolRouteState::Closing) { return false; }
    auto prefix = packet_adapters::inspectP1001LoginPrefix(packetFrame);
    if (prefix.status == packet_adapters::P1001LoginFrameStatus::Ready) {
        if (route->state != ProtocolRouteState::AwaitingLogin
            || !mProtocolRoutes.prepareLogin(identity.ownerKey, identity.connectionToken, kP1001Protocol)) {
            (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
            getSelf().getLogger().warn("MagicStar p1001 login canary stage=login_frame_duplicate");
            return false;
        }
        packet_adapters::prepareNativeLoginVersion(packetFrame, prefix);
        getSelf().getLogger().info("MagicStar p1001 login canary stage=login_frame_prepared protocol=1001");
        return true;
    }
    if (prefix.status != packet_adapters::P1001LoginFrameStatus::Unrelated) {
        (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
        getSelf().getLogger().warn("MagicStar p1001 login canary stage=login_frame_rejected");
        return false;
    }
    if (!mChunkRequestAdapterReady.load(std::memory_order_acquire)) { return true; }
    if (route->state != ProtocolRouteState::Routing
        && packet_adapters::p1001RequestNeedsForwardedLogin(packetFrame)) {
        (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
        getSelf().getLogger().warn("MagicStar p1001 chunk_requests status=before_login_rejected");
        return false;
    }
    std::string converted;
    std::size_t headerOffset = 0;
    auto header = packet_adapters::wire::readVarUInt<std::uint32_t>(packetFrame, headerOffset);
    if (header && (*header & 0x3ffU) == 144) {
        auto status = packet_adapters::convertP1001PlayerAuthInputFrameToP975(packetFrame, converted);
        if (status == packet_adapters::P1001TransactionStatus::Unchanged) {
            noteMovementInput(identity);
            return true;
        }
        if (status == packet_adapters::P1001TransactionStatus::Converted
            && mPlayerAuthInputAdapterReady.load(std::memory_order_acquire)) {
            packetFrame.swap(converted);
            noteMovementInput(identity);
            return true;
        }
        (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
        getSelf().getLogger().warn("MagicStar p1001 player_input status=inbound_rejected");
        return false;
    }
    if (header && (*header & 0x3ffU) == 30) {
        if (mTransactionAdapterReady.load(std::memory_order_acquire)
            && packet_adapters::convertP1001TransactionFrameToP975(packetFrame, converted)
                   == packet_adapters::P1001TransactionStatus::Converted) {
            packetFrame.swap(converted);
            return true;
        }
        (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
        getSelf().getLogger().warn("MagicStar p1001 transactions status=inbound_rejected");
        return false;
    }
    if (header && (*header & 0x3ffU) == 123) {
        auto name = packet_adapters::inspectP1001SoundName(packetFrame);
        auto sound = name && mSoundAdapterReady.load(std::memory_order_acquire)
            ? soundIdentityFromName(*name) : std::nullopt;
        if (sound && packet_adapters::convertP1001SoundFrameToP975(packetFrame, *sound, converted)
                         == packet_adapters::P1001SoundStatus::Converted) {
            packetFrame.swap(converted);
            return true;
        }
        (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
        getSelf().getLogger().warn("MagicStar p1001 sound status=inbound_rejected");
        return false;
    }
    auto status = packet_adapters::convertP1001InboundPacket(packetFrame, converted);
    if (status == packet_adapters::P1001InboundStatus::Unchanged) {
        return true;
    }
    if (status == packet_adapters::P1001InboundStatus::Converted) {
        packetFrame.swap(converted);
        return true;
    }
    (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
    getSelf().getLogger().warn("MagicStar p1001 chunk_requests status=rejected reason={}", static_cast<int>(status));
    return false;
}

bool MagicStar::bindNegotiatedProtocol(SessionIdentity const& identity, int protocol,
                                       std::uint64_t admission) {
    ProtocolRouteInsertResult binding = ProtocolRouteInsertResult::Duplicate;
    bool failedWithException = false;
    {
        // Disable must not observe an empty map and then remove hooks beneath a new route.
        std::scoped_lock lock(mIngressMutex, mRouteAdmissionMutex);
        if (!IsRequestAdmissionCurrentLocked(admission)) return false;
        try {
            if (mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Active) {
                binding = mProtocolRoutes.bind(identity.ownerKey, identity.connectionToken, protocol);
                if (binding == ProtocolRouteInsertResult::Inserted) {
                    auto admitted = mSessions.lookup(identity.ownerKey);
                    if (admitted && admitted->connectionToken == identity.connectionToken
                        && admitted->protocol == protocol && admitted->state == SessionState::Pending
                        && mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Active) {
                        return true;
                    }
                }
            }
        } catch (...) {
            failedWithException = true;
        }
        if (binding == ProtocolRouteInsertResult::Inserted) {
            (void)mProtocolRoutes.erase(identity.ownerKey, identity.connectionToken);
        }
        (void)mSessions.erase(identity.ownerKey, identity.connectionToken);
    }
    if (failedWithException) {
        getSelf().getLogger().warn("MagicStar p1001 login canary stage=route_exception");
    }
    getSelf().getLogger().warn("MagicStar p1001 login canary stage=route_rejected");
    return false;
}

void MagicStar::rejectP1001Outbound(NetworkIdentifier const& source, SubClientId recipientSubId) {
    auto identity = sessionIdentity(source);
    (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
    (void)mSessions.markClosing(identity.ownerKey, identity.connectionToken);
    if (auto handler = ll::service::getServerNetworkHandler()) {
        handler->disconnectClient(source, recipientSubId, Connection::DisconnectFailReason::BadPacket);
    }
}

void MagicStar::recordStage(char const* stage, NetworkIdentifier const& source) {
    if (!mStageProbeReady.load(std::memory_order_acquire)) {
        return;
    }
    auto identity = sessionIdentity(source);
    auto record = mSessions.lookup(identity.ownerKey);
    if (!record.has_value() || record->connectionToken != identity.connectionToken
        || (record->protocol != kCanonicalProtocol && record->protocol != kP1001Protocol)) {
        return;
    }

    std::size_t stageIndex = 0;
    if (std::string_view(stage) == "client_to_server_handshake_handle") {
        stageIndex = 0;
    } else if (std::string_view(stage) == "server_to_client_handshake_send_call") {
        stageIndex = 1;
    } else if (std::string_view(stage) == "player_connect_event") {
        stageIndex = 2;
    } else {
        return;
    }
    auto protocolIndex = record->protocol == kP1001Protocol ? 1U : 0U;
    auto index         = stageIndex * 2U + protocolIndex;
    auto count = mStageProbeCounters[index].fetch_add(1, std::memory_order_relaxed) + 1;
    getSelf().getLogger().info(
        "MagicStar p1001 stage_probe stage={} protocol={} count={}",
        stage,
        record->protocol,
        count
    );
}

void MagicStar::recordStageDiagnostic(StageDiagnosticStage stage) {
    if (!mStageDiagnosticReady.load(std::memory_order_acquire)) {
        return;
    }

    char const* token = nullptr;
    switch (stage) {
    case StageDiagnosticStage::NativeAuthSuccessCallbackEntry:
        token = "native_auth_success_callback_entry";
        break;
    case StageDiagnosticStage::NativeLoginValidationEntry:
        token = "native_login_validation_entry";
        break;
    case StageDiagnosticStage::ServerToClientHandshakeSendCallUncorrelated:
        token = "server_to_client_handshake_send_call_uncorrelated";
        break;
    case StageDiagnosticStage::ClientToServerHandshakeHandleUncorrelated:
        token = "client_to_server_handshake_handle_uncorrelated";
        break;
    case StageDiagnosticStage::PlayerConnectEventUncorrelated:
        token = "player_connect_event_uncorrelated";
        break;
    default:
        return;
    }

    auto index = static_cast<std::size_t>(stage);
    auto count = mStageDiagnosticCounters[index].fetch_add(1, std::memory_order_relaxed) + 1;
    getSelf().getLogger().info("MagicStar stage_diagnostic stage={} count={}", token, count);
}

void MagicStar::uninstallStageDiagnosticHooks() {
    mStageDiagnosticReady.store(false, std::memory_order_release);
    if (mStageDiagnosticValidationHookInstalled && tryUnhook<StageDiagnosticValidationHook>(
            "MagicStar stage_diagnostic status=validation_unhook_failed",
            "MagicStar stage_diagnostic status=validation_unhook_exception")) {
        mStageDiagnosticValidationHookInstalled = false;
    }
    if (mStageDiagnosticAuthHookInstalled && tryUnhook<StageDiagnosticAuthHook>(
            "MagicStar stage_diagnostic status=auth_unhook_failed",
            "MagicStar stage_diagnostic status=auth_unhook_exception")) {
        mStageDiagnosticAuthHookInstalled = false;
    }
}
#endif

bool MagicStar::installHooks() {
    auto& logger = getSelf().getLogger();
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    {
        std::scoped_lock lock(mIngressMutex);
        mLatestLoginReady.store(false, std::memory_order_release);
        mP2193LoginReady.store(false, std::memory_order_release);
        mP2259BootstrapReady.store(false, std::memory_order_release);
        mLatestStartGameReady.store(false, std::memory_order_release);
        mP2168BootstrapReady.store(false, std::memory_order_release);
        mP975BootstrapReady.store(false, std::memory_order_release);
        mP944BootstrapReady.store(false, std::memory_order_release);
        mP924BootstrapReady.store(false, std::memory_order_release);
        mP120BootstrapReady.store(0, std::memory_order_release);
        mP121BootstrapReady.store(0, std::memory_order_release);
        mLatestMovementProbeEnabled.store(false, std::memory_order_release);
        mLatestMovementProbe.clear();
        mLatestPositionTick.store(0, std::memory_order_relaxed);
    }
#endif
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    mStageDiagnosticFault = StageDiagnosticFault::Unset;
    mLoginCanaryReady.store(false, std::memory_order_release);
#endif

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    const auto settings = native::loadRuntimeConfig(getSelf().getConfigDir() / "config.json", logger);
    mLegacySelfSigned.store(settings.legacySelfSigned, std::memory_order_release);
    logger.info("MagicStar legacy_self_signed enabled={}", settings.legacySelfSigned);
    if (settings.dualTransportRequested) {
#if MAGICSTAR_MANAGED_RAKNET_LAB
        logger.info("MagicStar dual_transport status=requested protocol=2225");
#else
        logger.warn("MagicStar dual_transport status=unavailable reason=no_native_owner primary=unchanged");
#endif
    } else {
        logger.info("MagicStar dual_transport status=disabled");
    }
    const auto& policy = settings.compatibility;
    logger.info("MagicStar compatibility configured_1.20={} configured_1.21={} configured_1.26={} exclusions={}",
                policy.enable120, policy.enable121, policy.enable126, policy.disabledProtocols.size());
    configureTranslationCache(settings.cacheMiB);
#if defined(MAGICSTAR_SHARED_WORLD)
    if ((policy.enable120 || policy.enable121 || policy.enable126) && !loadSharedDefinitions()) return false;
#endif
    bool latest_world_verified = false;
    bool p2168_bootstrap_verified = false;
    bool p2193_bootstrap_verified = false;
    bool p2259_bootstrap_verified = false;
    bool p975_bootstrap_verified = false;
    bool p944_bootstrap_verified = false;
    bool p924_bootstrap_verified = false;
    unsigned p120_bootstrap_verified = 0;
    unsigned p121_bootstrap_verified = 0;
#endif
    try {
        if (!mNativeHooks.installCore(logger)) return false;
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        if (native::DiagnosticRequested("MAGICSTAR_P2168_START_GAME_CODEC")) {
            (void)native::probeP2225ToP2168StartGame(getSelf());
        }
        if (native::DiagnosticRequested("MAGICSTAR_P2168_INITIAL_WORLD_CODEC")) {
            (void)native::probeP2225ToP2168InitialWorld(getSelf());
        }
        if ((policy.allows(1001) || policy.allows(2168) || policy.allows(2193) || policy.allows(2259)) &&
            native::validateP2225BlockRegistry(getSelf())) {
            latest_world_verified = policy.allows(1001) && native::validateP2225ToP1001Startup(getSelf());
            p2168_bootstrap_verified = policy.allows(2168) && native::validateP2225ToP2168Bootstrap(getSelf());
            p2193_bootstrap_verified = policy.allows(2193) && native::validateP2225ToP2193Startup(getSelf());
            p2259_bootstrap_verified = policy.allows(2259) && native::validateP2225ToP2259Startup();
#if MAGICSTAR_MANAGED_RAKNET_LAB
            if (p2259_bootstrap_verified) native::checkP2259OffhandExchange(getSelf());
#endif
        }
        p975_bootstrap_verified = policy.allows(975) && native::validateP2225ToP975Bootstrap(getSelf());
        p944_bootstrap_verified = policy.allows(944) && native::validateP2225ToP944Bootstrap(getSelf());
        p924_bootstrap_verified = policy.allows(924) && native::validateP2225ToP924Bootstrap(getSelf());
#if defined(MAGICSTAR_SHARED_WORLD)
        if (policy.enable120 && native::validateP2225LoadingEnd(getSelf())) {
            for (const int protocol : kP120Protocols) {
                if (policy.allows(protocol) && translation::Items120::get(protocol))
                    p120_bootstrap_verified |= P120ReadinessBit(protocol);
            }
        }
#elif MAGICSTAR_MANAGED_RAKNET_LAB && MAGICSTAR_MIXED_NATIVE_LANES
        const bool all120 = native::DiagnosticRequested("MAGICSTAR_P120_LOOPBACK");
        if (settings.dualTransportRequested && (all120 || native::DiagnosticRequested("MAGICSTAR_P671_LOOPBACK")) &&
            !GetEnvironmentVariableA("MAGICSTAR_RAKNET_IPV4", nullptr, 0) && GetLastError() == ERROR_ENVVAR_NOT_FOUND) {
            const bool loadingReady = native::validateP2225LoadingEnd(getSelf());
            for (int protocol : kP120Protocols) {
                if (!all120 && protocol != 671) continue;
                const bool verified = loadingReady && native::probeP2225ToP120InitialWorld(getSelf(), protocol);
                if (verified) p120_bootstrap_verified |= P120ReadinessBit(protocol);
                logger.info("MagicStar p{}_bootstrap stage={}", protocol, verified ? "verified" : "rejected");
            }
        }
#endif
        if (const auto allowed = policy.allowed121Mask()) {
            p121_bootstrap_verified = native::validateP2225ToP121Bootstrap(getSelf()) & allowed;
        }
        if ((p120_bootstrap_verified || (p121_bootstrap_verified & packet_adapters::kP121UwpProtocols)) &&
            !mNativeHooks.installLegacyWindowsLogin(logger)) {
            p120_bootstrap_verified = 0;
            p121_bootstrap_verified &= ~packet_adapters::kP121UwpProtocols;
        }
        if (latest_world_verified || p2168_bootstrap_verified || p2193_bootstrap_verified || p2259_bootstrap_verified ||
            p975_bootstrap_verified || p944_bootstrap_verified || p924_bootstrap_verified || p121_bootstrap_verified ||
            p120_bootstrap_verified) {
            if (!mNativeHooks.installLegacyLogin(logger) || !mNativeHooks.installLegacyWorld(logger)) return false;
        }
#endif
    } catch (...) {
        logger.error("MagicStar disabled: exception while installing ABI hooks");
        return false;
    }

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    {
        std::scoped_lock lock(mIngressMutex);
        if (isStopping()) return false;
        const bool shared_hooks_ready = mNativeHooks.legacyWorldInstalled();
        mLatestLoginReady.store(shared_hooks_ready && latest_world_verified,
                                std::memory_order_release);
        mP2193LoginReady.store(shared_hooks_ready && p2193_bootstrap_verified,
                              std::memory_order_release);
        mP2259BootstrapReady.store(shared_hooks_ready && p2259_bootstrap_verified, std::memory_order_release);
        mLatestStartGameReady.store(shared_hooks_ready && latest_world_verified,
                                   std::memory_order_release);
        mP2168BootstrapReady.store(shared_hooks_ready && p2168_bootstrap_verified,
                                  std::memory_order_release);
        mP975BootstrapReady.store(shared_hooks_ready && p975_bootstrap_verified, std::memory_order_release);
        mP944BootstrapReady.store(shared_hooks_ready && p944_bootstrap_verified, std::memory_order_release);
        mP924BootstrapReady.store(shared_hooks_ready && p924_bootstrap_verified, std::memory_order_release);
        mP120BootstrapReady.store(shared_hooks_ready ? p120_bootstrap_verified : 0, std::memory_order_release);
        mP121BootstrapReady.store(shared_hooks_ready ? p121_bootstrap_verified : 0, std::memory_order_release);
    }
#if MAGICSTAR_MANAGED_RAKNET_LAB
    // The listener snapshots enabled protocols once on its first network tick.
    if (settings.dualTransportRequested) lab::arm(settings.rakNetBindIPv4);
#endif
#endif
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    const auto stage = [&](int protocol, bool ready) {
        if (!policy.allows(protocol)) return "disabled_by_config";
        return ready ? "ready" : "contract_unavailable";
    };
    logger.info("MagicStar latest_login stage={}", stage(1001, IsLatestLoginProtocolReady(1001)));
    logger.info("MagicStar latest_start_game stage={}", stage(1001, IsLatestWorldProtocolReady(1001)));
    logger.info("MagicStar p2193_login stage={}", stage(2193, IsLatestLoginProtocolReady(2193)));
    for (const int protocol : {975, 944, 924, 2168, 2259}) {
        logger.info("MagicStar p{}_bootstrap stage={}", protocol, stage(protocol, IsLatestWorldProtocolReady(protocol)));
    }
    for (const auto protocol : packet_adapters::kP121SupportedProtocols) {
        logger.info("MagicStar p{}_bootstrap stage={}", protocol, stage(protocol, IsLatestWorldProtocolReady(protocol)));
    }
    bool const movementProbeRequested = native::DiagnosticRequested("MAGICSTAR_LATEST_P1001_MOVEMENT_PROBE");
    bool movementProbeReady = movementProbeRequested && mLatestLoginReady.load(std::memory_order_acquire)
        && mLatestStartGameReady.load(std::memory_order_acquire);
    if (movementProbeReady) {
        try {
            auto level = ll::service::getLevel();
            if (level) { level->forEachPlayer([](Player&) { return true; }); }
            else { movementProbeReady = false; }
        } catch (...) { movementProbeReady = false; }
    }
    mLatestMovementProbe.clear();
    mLatestPositionTick.store(0, std::memory_order_relaxed);
    mLatestMovementProbeEnabled.store(movementProbeReady, std::memory_order_release);
    if (movementProbeRequested) {
        logger.info("MagicStar p1001 movement_probe status={}", movementProbeReady ? "ready" : "prerequisite_unavailable");
    }
#endif

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    bool const wantsStartGame = startGameAdapterEnvironmentEnabled();
    bool const wantsChunkRequests = chunkRequestAdapterEnvironmentEnabled();
    bool const wantsInventory = inventoryAdapterEnvironmentEnabled();
    bool const wantsSound = soundAdapterEnvironmentEnabled();
    bool const wantsTransactions = transactionAdapterEnvironmentEnabled();
    bool const wantsPlayerAuthInput = playerAuthInputAdapterEnvironmentEnabled();
    if (!loginCanaryEnvironmentEnabled()) {
        logger.info("MagicStar p1001 login canary stage=environment_disabled");
    } else if (validateLoginCanaryAbi()) {
        int loginResult = -1;
        try {
            loginResult = LoginHook::hook();
        } catch (...) {
            logger.warn("MagicStar p1001 login canary stage=hook_exception");
        }
        if (loginResult == 0) {
            mLoginHookInstalled = true;
            logger.info("MagicStar p1001 login canary stage=hook_ready");
        } else if (loginResult != -1) {
            logger.warn("MagicStar p1001 login canary stage=hook_failed result={}", loginResult);
        }
    }

    if (wantsStartGame && mLoginHookInstalled) {
        int startGameResult = -1;
        try {
            if (validateStartGameAdapterAbi()) {
                startGameResult = P1001OutboundSendHook::hook();
            }
        } catch (...) {
            logger.warn("MagicStar p1001 start_game status=hook_exception");
        }
        if (startGameResult == 0) {
            mOutboundSendHookInstalled = true;
            mStartGameAdapterReady.store(true, std::memory_order_release);
            logger.info("MagicStar p1001 start_game status=send_hook_ready");
        } else {
            logger.warn("MagicStar p1001 start_game status=hook_unavailable");
        }
    }

    if (mLoginHookInstalled) {
        int receiveResult = -1;
        try { receiveResult = P1001InboundReceiveHook::hook(); }
        catch (...) { logger.warn("MagicStar p1001 login canary stage=receive_hook_exception"); }
        if (receiveResult == 0) {
            mInboundReceiveHookInstalled = true;
            mInboundBoundaryObserved.store(false, std::memory_order_relaxed);
            logger.info("MagicStar p1001 login canary stage=receive_hook_ready");
        } else { logger.warn("MagicStar p1001 login canary stage=receive_hook_unavailable"); }
    }
    if (wantsChunkRequests) {
        bool chunkRequestsValid = false;
        if (mInboundReceiveHookInstalled && mStartGameAdapterReady.load(std::memory_order_acquire)) {
            try { chunkRequestsValid = validateChunkRequestAdapterAbi(); }
            catch (...) { logger.warn("MagicStar p1001 chunk_requests status=contract_exception"); }
        }
        if (chunkRequestsValid) {
            mChunkRequestAdapterReady.store(true, std::memory_order_release);
            logger.info("MagicStar p1001 chunk_requests status=ready");
        } else {
            mStartGameAdapterReady.store(false, std::memory_order_release);
            logger.warn("MagicStar p1001 chunk_requests status=unavailable");
        }
    }

    if (wantsInventory) {
        bool inventoryValid = false;
        if (mStartGameAdapterReady.load(std::memory_order_acquire)) {
            try {
                inventoryValid = validateInventoryAdapterAbi();
            } catch (...) {
                logger.warn("MagicStar p1001 inventory status=hook_exception");
            }
        }
        if (inventoryValid) {
            mInventoryAdapterReady.store(true, std::memory_order_release);
        } else {
            logger.warn("MagicStar p1001 inventory status=unavailable");
        }
    }

    if (wantsSound) {
        bool soundValid = false;
        if (mStartGameAdapterReady.load(std::memory_order_acquire)
            && mChunkRequestAdapterReady.load(std::memory_order_acquire)) {
            try {
                soundValid = validateSoundAdapterAbi();
            } catch (...) {}
        }
        mSoundAdapterReady.store(soundValid, std::memory_order_release);
        if (!soundValid) {
            logger.warn("MagicStar p1001 sound status=unavailable");
        }
    }

    if (mStartGameAdapterReady.load(std::memory_order_acquire)) {
        int broadcastResult = -1;
        try {
            broadcastResult = P1001BroadcastHook::hook();
        } catch (...) {
            logger.warn("MagicStar p1001 outbound status=broadcast_hook_exception");
        }
        if (broadcastResult == 0) {
            mOutboundBroadcastHookInstalled = true;
            {
                std::scoped_lock lock(mOutboundSnapshotMutex);
                mOutboundSnapshotVerified.store(false, std::memory_order_release);
            }
            logger.info("MagicStar p1001 start_game status=ready");
            if (mInventoryAdapterReady.load(std::memory_order_acquire)) {
                logger.info("MagicStar p1001 inventory status=ready");
            }
            if (mSoundAdapterReady.load(std::memory_order_acquire)) {
                logger.info("MagicStar p1001 sound status=ready");
            }
        } else {
            mStartGameAdapterReady.store(false, std::memory_order_release);
            mInventoryAdapterReady.store(false, std::memory_order_release);
            mSoundAdapterReady.store(false, std::memory_order_release);
            logger.warn("MagicStar p1001 outbound status=broadcast_hook_unavailable");
        }
    }

    if (wantsTransactions) {
        bool transactionValid = false;
        if (mStartGameAdapterReady.load(std::memory_order_acquire)
            && mChunkRequestAdapterReady.load(std::memory_order_acquire)) {
            try {
                transactionValid = validateTransactionAdapterAbi();
            } catch (...) {}
        }
        mTransactionAdapterReady.store(transactionValid, std::memory_order_release);
        if (transactionValid) {
            logger.info("MagicStar p1001 transactions status=ready");
        } else {
            logger.warn("MagicStar p1001 transactions status=unavailable");
        }
    }

    if (wantsPlayerAuthInput) {
        bool playerInputValid = false;
        if (mTransactionAdapterReady.load(std::memory_order_acquire)) {
            playerInputValid = validatePlayerAuthInputAdapterAbi();
        }
        mPlayerAuthInputAdapterReady.store(playerInputValid, std::memory_order_release);
        logger.info("MagicStar p1001 player_input status={}", playerInputValid ? "ready" : "unavailable");
    }

    // Publish admission only after every requested adapter is installed; a partial pipeline must never forward Login.
    bool const pipelineReady = mLoginHookInstalled && mInboundReceiveHookInstalled
        && (!wantsStartGame || (mStartGameAdapterReady.load(std::memory_order_acquire)
                               && mOutboundBroadcastHookInstalled))
        && (!wantsChunkRequests || mChunkRequestAdapterReady.load(std::memory_order_acquire))
        && (!wantsInventory || mInventoryAdapterReady.load(std::memory_order_acquire))
        && (!wantsSound || mSoundAdapterReady.load(std::memory_order_acquire))
        && (!wantsTransactions || mTransactionAdapterReady.load(std::memory_order_acquire))
        && (!wantsPlayerAuthInput || mPlayerAuthInputAdapterReady.load(std::memory_order_acquire));
    mLoginCanaryReady.store(pipelineReady, std::memory_order_release);
    mMovementProbeTick.store(0, std::memory_order_relaxed);
    mMovementProbe.clear();
    clearRespawnBindings();
    bool probeReady = pipelineReady && mPlayerAuthInputAdapterReady.load(std::memory_order_acquire)
        && movementProbeEnvironmentEnabled();
    if (probeReady) {
        try {
            auto level = ll::service::getLevel();
            if (level) { level->forEachPlayer([](Player&) { return true; }); }
            else { probeReady = false; }
        } catch (...) { probeReady = false; }
    }
    mMovementProbeEnabled.store(probeReady, std::memory_order_release);
    auto bindingReady = probeReady && validateRespawnBindingAbi();
    mRespawnBindingReady.store(bindingReady, std::memory_order_release);
    auto loadingReady = probeReady && validateInitialLoadingAbi();
    if (movementProbeEnvironmentEnabled()) {
        logger.info("MagicStar p1001 respawn_binding status={}", bindingReady ? "ready" : "unavailable");
        logger.info("MagicStar p1001 loading_end_contract status={}", loadingReady ? "verified" : "unavailable");
        logger.info("MagicStar p1001 movement_probe status={}", probeReady ? "ready" : "prerequisite_unavailable");
    }
    if (pipelineReady) {
        logger.info("MagicStar p1001 login canary stage=ready");
    }

    if (stageProbeEnvironmentEnabled() && mLoginCanaryReady.load(std::memory_order_acquire)) {
        for (auto& counter : mStageProbeCounters) {
            counter.store(0, std::memory_order_relaxed);
        }
        int inboundResult = -1;
        try {
            inboundResult = StageProbeInboundHook::hook();
        } catch (...) {
            logger.warn("MagicStar p1001 stage_probe status=inbound_hook_exception");
        }
        if (inboundResult == 0) {
            mStageProbeInboundHookInstalled = true;
            logger.info("MagicStar p1001 stage_probe status=inbound_hook_ready");

            int sendResult = -1;
            try {
                sendResult = StageProbeSendHook::hook();
            } catch (...) {
                logger.warn("MagicStar p1001 stage_probe status=send_hook_exception");
            }
            if (sendResult == 0) {
                mStageProbeSendHookInstalled = true;
                logger.info("MagicStar p1001 stage_probe status=send_hook_ready");
            } else if (sendResult != -1) {
                logger.warn("MagicStar p1001 stage_probe status=send_hook_unavailable");
            }
        } else if (inboundResult != -1) {
            logger.warn("MagicStar p1001 stage_probe status=inbound_hook_failed");
        }
    } else if (stageProbeEnvironmentEnabled()) {
        logger.info("MagicStar p1001 stage_probe status=login_canary_unavailable");
    }

    if (stageDiagnosticEnvironmentEnabled()
        && stageProbeEnvironmentEnabled()
        && mLoginCanaryReady.load(std::memory_order_acquire)
        && mStageProbeInboundHookInstalled
        && mStageProbeSendHookInstalled) {
        mStageDiagnosticFault = stageDiagnosticFaultFromEnvironment();
        for (auto& counter : mStageDiagnosticCounters) {
            counter.store(0, std::memory_order_relaxed);
        }

        if (mStageDiagnosticFault == StageDiagnosticFault::Invalid) {
            logger.warn("MagicStar stage_diagnostic status=fault_rejected");
        } else if (mStageDiagnosticFault == StageDiagnosticFault::AuthHookInstallFailure) {
            logger.warn(
                "MagicStar stage_diagnostic status=fault_injected "
                "fault=auth_hook_install_failure"
            );
            logger.warn("MagicStar stage_diagnostic status=hooks_unavailable");
        } else {
            int authResult = -1;
            try {
                authResult = StageDiagnosticAuthHook::hook();
            } catch (...) {
                logger.warn("MagicStar stage_diagnostic status=auth_hook_exception");
            }
            if (authResult == 0) {
                mStageDiagnosticAuthHookInstalled = true;
                logger.info("MagicStar stage_diagnostic status=auth_hook_ready");

                if (mStageDiagnosticFault
                    == StageDiagnosticFault::ValidationHookInstallFailure) {
                    logger.warn(
                        "MagicStar stage_diagnostic status=fault_injected "
                        "fault=validation_hook_install_failure"
                    );
                    uninstallStageDiagnosticHooks();
                    logger.warn("MagicStar stage_diagnostic status=hooks_unavailable");
                } else {
                    int validationResult = -1;
                    try {
                        validationResult = StageDiagnosticValidationHook::hook();
                    } catch (...) {
                        logger.warn(
                            "MagicStar stage_diagnostic status=validation_hook_exception"
                        );
                    }
                    if (validationResult == 0) {
                        mStageDiagnosticValidationHookInstalled = true;
                        logger.info(
                            "MagicStar stage_diagnostic status=validation_hook_ready"
                        );
                    } else {
                        uninstallStageDiagnosticHooks();
                        logger.warn("MagicStar stage_diagnostic status=hooks_unavailable");
                    }
                }
            } else {
                logger.warn("MagicStar stage_diagnostic status=hooks_unavailable");
            }
        }
    }
#endif

    return true;
}

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
bool MagicStar::uninstallHistoricalHooks() {
    mLoginCanaryReady.store(false, std::memory_order_release);
    mInventoryAdapterReady.store(false, std::memory_order_release);
    mSoundAdapterReady.store(false, std::memory_order_release);
    mTransactionAdapterReady.store(false, std::memory_order_release);
    mPlayerAuthInputAdapterReady.store(false, std::memory_order_release);
    mMovementProbeEnabled.store(false, std::memory_order_release);
    mMovementProbe.clear();
    clearRespawnBindings();
    mChunkRequestAdapterReady.store(false, std::memory_order_release);
    mStartGameAdapterReady.store(false, std::memory_order_release);
    mStageProbeReady.store(false, std::memory_order_release);
    mStageDiagnosticReady.store(false, std::memory_order_release);
    if (mOutboundBroadcastHookInstalled && tryUnhook<P1001BroadcastHook>(
            "MagicStar p1001 outbound status=broadcast_unhook_failed", "MagicStar p1001 outbound status=broadcast_unhook_exception")) {
        mOutboundBroadcastHookInstalled = false;
    }
    if (mInboundReceiveHookInstalled && tryUnhook<P1001InboundReceiveHook>(
            "MagicStar p1001 chunk_requests status=unhook_failed",
            "MagicStar p1001 chunk_requests status=unhook_exception")) {
        mInboundReceiveHookInstalled = false;
    }
    if (mOutboundSendHookInstalled && tryUnhook<P1001OutboundSendHook>(
            "MagicStar p1001 start_game status=unhook_failed",
            "MagicStar p1001 start_game status=unhook_exception")) {
        mOutboundSendHookInstalled = false;
    }
    uninstallStageDiagnosticHooks();
    if (mStageProbeSendHookInstalled && tryUnhook<StageProbeSendHook>(
            "MagicStar p1001 stage_probe status=send_unhook_failed",
            "MagicStar p1001 stage_probe status=send_unhook_exception")) {
        mStageProbeSendHookInstalled = false;
    }
    if (mStageProbeInboundHookInstalled && tryUnhook<StageProbeInboundHook>(
            "MagicStar p1001 stage_probe status=inbound_unhook_failed",
            "MagicStar p1001 stage_probe status=inbound_unhook_exception")) {
        mStageProbeInboundHookInstalled = false;
    }
    if (mLoginHookInstalled && tryUnhook<LoginHook>(
            "MagicStar p1001 login canary stage=unhook_failed",
            "MagicStar p1001 login canary stage=unhook_exception")) {
        mLoginHookInstalled = false;
    }
    return !mLoginHookInstalled && !mOutboundSendHookInstalled && !mOutboundBroadcastHookInstalled &&
           !mInboundReceiveHookInstalled && !mStageProbeSendHookInstalled && !mStageProbeInboundHookInstalled &&
           !mStageDiagnosticAuthHookInstalled && !mStageDiagnosticValidationHookInstalled;
}
#endif

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
bool MagicStar::processLogin(
    NetworkIdentifier const&                   source,
    std::shared_ptr<LoginPacket> const& packet
) {
    if (!packet) {
        getSelf().getLogger().warn("MagicStar p1001 login canary stage=login_null_drop");
        return false;
    }

    int protocol = packet->mClientNetworkVersion;
    auto identity = sessionIdentity(source);
    auto route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
    if (!route || route->protocol != kP1001Protocol) {
        return protocol != kP1001Protocol;
    }
    if (!mLoginCanaryReady.load(std::memory_order_acquire) || protocol != kCanonicalProtocol
        || route->state != ProtocolRouteState::LoginPrepared) {
        (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
        getSelf().getLogger().warn("MagicStar p1001 login canary stage=protocol_pair_rejected");
        return false;
    }
    if (!mSessions.markLoginForwarded(identity.ownerKey, identity.connectionToken, kP1001Protocol)
        || !mProtocolRoutes.activate(identity.ownerKey, identity.connectionToken, kP1001Protocol)) {
        (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
        (void)mSessions.erase(identity.ownerKey, identity.connectionToken);
        getSelf().getLogger().warn("MagicStar p1001 login canary stage=login_drop protocol=1001");
        return false;
    }
    getSelf().getLogger().info(
        "MagicStar p1001 login canary stage=login_forward protocol=1001 native_request_present={}",
        static_cast<bool>(packet->mConnectionRequest.get())
    );
    return true;
}
#endif

bool MagicStar::enable() {
    native::HookControlOperation operation(mHookControlBusy);
    if (!operation) return false;

    const auto lifecycle = mHookLifecycle.load(std::memory_order_acquire);
    if (lifecycle == NativeHookLifecycle::Active) return true;
    if (lifecycle != NativeHookLifecycle::Inactive) {
        getSelf().getLogger().warn("MagicStar F001 status=enable_refused_lifecycle_pending");
        return false;
    }

    auto& logger = getSelf().getLogger();
    if (!native::validateBackendAbi(logger)) {
        logger.error("MagicStar extension disabled; BDS retains its native protocol");
        return true;
    }

    mListeners.reserve(4);
    const auto registration = mCallbacks.prepare();
    const auto abandonSetup = [&] {
        {
            std::scoped_lock lock(mIngressMutex);
            mCallbacks.close();
            revokeAdmissionsLocked();
            if (!isStopping())
                mHookLifecycle.store(NativeHookLifecycle::RemovalPending, std::memory_order_release);
        }
        if (!removeRuntimeListeners() || isStopping()) return false;
        clearRuntimeState();
        mHookLifecycle.store(NativeHookLifecycle::Inactive, std::memory_order_release);
        logger.error("MagicStar extension disabled; BDS retains its native protocol");
        return true;
    };

    try {
        auto& eventBus = ll::event::EventBus::getInstance();
        auto stopping = eventBus.emplaceListener<ll::event::ServerStoppingEvent>(
            [this, registration](ll::event::ServerStoppingEvent&) { stopRuntimeAdmission(registration); }
        );
        mListeners.push_back(stopping);
        if (!stopping || isStopping() || !installHooks()) return abandonSetup();

        auto playerConnectListener = eventBus.emplaceListener<ll::event::PlayerConnectEvent>(
            [this, registration](ll::event::PlayerConnectEvent& event) {
                if (auto callback = mCallbacks.tryEnter(registration)) onPlayerConnect(event);
            }
        );
        mListeners.push_back(playerConnectListener);
        auto tick = eventBus.emplaceListener<ll::event::ServerLevelTickEvent>(
            [this, registration](ll::event::ServerLevelTickEvent& event) {
                if (auto callback = mCallbacks.tryEnter(registration)) onServerTick(event);
            }
        );
        mListeners.push_back(tick);
        if (!playerConnectListener || !tick) return abandonSetup();

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        if (mLatestMovementProbeEnabled.load(std::memory_order_acquire)) {
            mListeners.push_back(eventBus.emplaceListener<ll::event::PlayerAttackEvent>(
                [this, registration](ll::event::PlayerAttackEvent& event) {
                    if (auto callback = mCallbacks.tryEnter(registration)) observeLatestAttack(event);
                }
            ));
        }
#endif

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
        bool stageDiagnosticPlayerConnectListenerAvailable = static_cast<bool>(playerConnectListener);
        if (mStageDiagnosticFault == StageDiagnosticFault::PlayerConnectListenerUnavailable
            && mStageDiagnosticAuthHookInstalled
            && mStageDiagnosticValidationHookInstalled
            && stageDiagnosticPlayerConnectListenerAvailable) {
            stageDiagnosticPlayerConnectListenerAvailable = false;
            getSelf().getLogger().warn(
                "MagicStar stage_diagnostic status=fault_injected "
                "fault=player_connect_listener_unavailable"
            );
        }
        if (mStageProbeInboundHookInstalled) {
            mStageProbeReady.store(true, std::memory_order_release);
            if (mStageProbeSendHookInstalled) {
                getSelf().getLogger().info("MagicStar p1001 stage_probe status=ready send_hook=ready");
            } else {
                getSelf().getLogger().info("MagicStar p1001 stage_probe status=ready send_hook=unavailable");
            }
        }
        if (mStageDiagnosticAuthHookInstalled
            && mStageDiagnosticValidationHookInstalled
            && mStageProbeInboundHookInstalled
            && mStageProbeSendHookInstalled
            && stageDiagnosticPlayerConnectListenerAvailable) {
            mStageDiagnosticReady.store(true, std::memory_order_release);
            getSelf().getLogger().info("MagicStar stage_diagnostic status=ready");
        } else if (mStageDiagnosticAuthHookInstalled
                   || mStageDiagnosticValidationHookInstalled) {
            uninstallStageDiagnosticHooks();
            if (stageDiagnosticPlayerConnectListenerAvailable) {
                getSelf().getLogger().warn("MagicStar stage_diagnostic status=hooks_incomplete");
            } else {
                getSelf().getLogger().warn("MagicStar stage_diagnostic status=listener_unavailable");
            }
        }
#endif
    } catch (...) {
        logger.error("MagicStar F001 status=listener_setup_exception");
        return abandonSetup();
    }

    {
        std::scoped_lock lock(mIngressMutex);
        if (isStopping()) return false;
        ++mRequestAdmissionEpoch;
        mHookLifecycle.store(NativeHookLifecycle::Active, std::memory_order_release);
        const auto activated = mCallbacks.activate(registration);
        assert(activated);
        (void)activated;
    }

    logger.info("MagicStar enabled: canonical p{}", kCanonicalProtocol);
    return true;
}

bool MagicStar::disable() {
    native::HookControlOperation operation(mHookControlBusy);
    if (!operation) return false;
#if MAGICSTAR_MANAGED_RAKNET_LAB
    if (!isStopping() && lab::ownsListener()) {
        getSelf().getLogger().warn("MagicStar dual_transport status=disable_requires_restart");
        return false;
    }
#endif

    bool latestConnectionsActive = false;
    bool historicalConnectionsActive = false;
    bool callbacksBusy = false;
    {
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
        std::scoped_lock lock(mIngressMutex, mRouteAdmissionMutex);
        historicalConnectionsActive = mHookLifecycle.load(std::memory_order_acquire) ==
            NativeHookLifecycle::Active && !mProtocolRoutes.empty();
#else
        std::scoped_lock lock(mIngressMutex);
#endif
        // leaveGameSync still owns final sends and connection close after the
        // loader calls disable. The stop generation has already sealed work.
        if (isStopping()) return true;
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        PurgeExpiredIngressLocked();
        latestConnectionsActive = mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Active &&
            mIngressConnections.hasLoginOwners();
#endif
        if (!latestConnectionsActive && !historicalConnectionsActive) {
            callbacksBusy = !mCallbacks.tryCloseWhenIdle();
            if (!callbacksBusy) revokeAdmissionsLocked();
        }
    }
    if (latestConnectionsActive) {
        getSelf().getLogger().warn("MagicStar latest_login stage=disable_refused_connections_active");
        return false;
    }
    if (historicalConnectionsActive) {
        getSelf().getLogger().warn("MagicStar p1001 lifecycle status=disable_refused_connections_active");
        return false;
    }
    if (callbacksBusy) {
        getSelf().getLogger().warn("MagicStar F001 status=disable_retry_callbacks_active");
        return false;
    }

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    if (!uninstallHistoricalHooks()) return false;
#endif
    if (!removeRuntimeListeners()) return false;
    clearRuntimeState();
    mHookLifecycle.store(NativeHookLifecycle::Inactive, std::memory_order_release);
    return true;
}

bool MagicStar::removeRuntimeListeners() {
    auto& eventBus = ll::event::EventBus::getInstance();
    for (auto listener = mListeners.begin(); listener != mListeners.end();) {
        try {
            if (!*listener || eventBus.removeListener(*listener) || !eventBus.hasListener(*listener)) {
                listener = mListeners.erase(listener);
                continue;
            }
            getSelf().getLogger().warn("MagicStar F001 status=listener_unsubscribe_failed");
        } catch (...) {
            getSelf().getLogger().warn("MagicStar F001 status=listener_unsubscribe_exception");
        }
        ++listener;
    }
    return mListeners.empty();
}

bool MagicStar::unload() {
    native::HookControlOperation operation(mHookControlBusy);
    if (!operation) return false;

    // The host does not fence already dispatched detours or listener
    // snapshots before freeing the DLL. Their code belongs to this process.
    if (mNativeHooks.mayHavePublished() || mCallbacks.wasPrepared()) {
        getSelf().getLogger().warn("MagicStar F001 status=unload_requires_restart");
        return false;
    }
    return mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Inactive &&
           mListeners.empty();
}

} // namespace magicstar

LL_REGISTER_MOD(magicstar::MagicStar, magicstar::MagicStar::getInstance());
