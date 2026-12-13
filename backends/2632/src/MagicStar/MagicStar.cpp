#include "MagicStar/MagicStar.h"
#include "MagicStar/Native/P1001BackendTransport.h"
#include "MagicStar/PacketAdapters/P2168BlockProjectionToP2225.h"
#include <fstream>
#include <filesystem>

#include "MagicStar/Native/BackendAbiValidator.h"
#include "MagicStar/Native/HookControlOperation.h"
#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/PacketAdapters/PacketWire.h"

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

#if defined(_WIN32)
#    include <Windows.h>
#endif

namespace magicstar {
namespace {

constexpr int kCanonicalProtocol = ProtocolRegistry::kCanonicalProtocol;

using native::sessionIdentity;

std::shared_ptr<const native::P1001BackendWorldAssets> LoadWorldAssets(const std::filesystem::path& dir) {
    using namespace packet_adapters;
    auto world = std::make_shared<native::P1001BackendWorldAssets>();
    auto read = [&](const char* name, std::string& bytes, std::size_t length, std::string_view expected) {
        std::ifstream input(dir / name, std::ios::binary);
        bytes.resize(length);
        if (!input.read(bytes.data(), length) || input.peek() != std::char_traits<char>::eof() || input.bad())
            return false;
        return sha256Hex(std::span(reinterpret_cast<const std::uint8_t*>(bytes.data()), length)) == expected;
    };
    world->client_registry_sha256 = "43a9ef888f7d13911c9203daf5a533000cdb62602a2886d54ffc2e4bea70e71b";
    if (!read("p1001-start-game.definitions", world->client_start_game_definitions,
              detail::kP1001TargetDefinitionBytes, detail::kP1001TargetDefinitionSha256) ||
        !read("p1001-client-items.bin", world->client_item_registry, 113566, world->client_registry_sha256) ||
        !read("p1001-client-actors.bin", world->client_actor_identifiers, 8971,
              detail::kP1001ActorIdentifiersClientSha256)) return {};
    // Only shared state hashes may travel back in inventory requests.
    world->exact_blocks.lookup = ProjectP2168ExactBlockNetworkIdToP2225;
    world->project_block = ProjectP2168TerrainBlockToP2225;
    return world;
}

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

void MagicStar::onServerTick(ll::event::ServerLevelTickEvent& event) {
    (void)mSessions.purgeExpired();
    {
        std::scoped_lock lock(mIngressMutex);
        mP1001LevelThread = std::this_thread::get_id();
    }
    (void)event;
}

void MagicStar::bindIngress(
    NetworkIdentifier const& source, std::shared_ptr<BatchedNetworkPeer> const& peer,
    int protocol, std::uint64_t admission
) noexcept {
    try {
        auto identity = sessionIdentity(source);
        std::uint64_t sequence;
        {
            std::scoped_lock lock(mIngressMutex);
            if (!peer || !IsRequestAdmissionCurrentLocked(admission)) return;
            PurgeExpiredIngressLocked();
            IngressRecord record{{}, std::move(identity), 0, source.mType, protocol};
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
      PurgeExpiredIngressLocked();
      auto* record = mIngressConnections.findPeer(peer);
      if (!record) return;
      const auto retained = IngressLedger::retain(peer, *record);
      if (!retained || record->firstFrameObserved) return;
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
            PurgeExpiredIngressLocked();
            count = retireP1001OwnersLocked();
        }
        getSelf().getLogger().info("MagicStar ingress status=stop count={}", count);
    } catch (...) {}
}

void MagicStar::clearRuntimeState() {
    {
        std::scoped_lock lock(mIngressMutex);
        (void)retireP1001OwnersLocked();
        mP1001LevelThread = {};
        mP1001World.reset();
        (void)mIngressConnections.clear();
    }
    mSessions.clear();
}

bool MagicStar::installHooks() {
    auto& logger = getSelf().getLogger();

    try {
        if (!mNativeHooks.installCore(logger)) return false;
        auto assets = LoadWorldAssets(getSelf().getConfigDir());
        if (!assets) {
            logger.error("MagicStar missing or invalid protocol 2225 client catalogs");
            return false;
        }
        if (!mNativeHooks.installP1001Transport(logger)) return false;
        std::scoped_lock lock(mIngressMutex);
        mP1001World = std::move(assets);
    } catch (...) {
        logger.error("MagicStar disabled: exception while installing ABI hooks");
        return false;
    }

    return true;
}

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

    logger.info("MagicStar enabled: native p{}, RakNet client p2225", kCanonicalProtocol);
    return true;
}

bool MagicStar::disable() {
    native::HookControlOperation operation(mHookControlBusy);
    if (!operation) return false;

    bool latestConnectionsActive = false;
    bool historicalConnectionsActive = false;
    bool callbacksBusy = false;
    {
        std::scoped_lock lock(mIngressMutex);
        // leaveGameSync still owns final sends and connection close after the
        // loader calls disable. The stop generation has already sealed work.
        if (isStopping()) return true;
        PurgeExpiredIngressLocked();
        latestConnectionsActive = hasP1001OwnersLocked();
        if (!latestConnectionsActive && !historicalConnectionsActive) {
            callbacksBusy = !mCallbacks.tryCloseWhenIdle();
            if (!callbacksBusy) revokeAdmissionsLocked();
        }
    }
    if (latestConnectionsActive) {
        getSelf().getLogger().warn("MagicStar p1001_backend stage=disable_refused_connections_active");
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
