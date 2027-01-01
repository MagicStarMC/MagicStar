// The standalone link probe has no hooks. Only the dual-transport build can
// load the secondary transport into the pinned server process.
#if MAGICSTAR_MANAGED_RAKNET_LAB
#include "MagicStar/BackendProfile.h"
#ifdef MAGICSTAR_LEGACY_DISCOVERY
#include "MagicStar/Runtime/CompatibilityPolicy.h"
#include "ll/api/io/Logger.h"
#else
#include "MagicStar/MagicStar.h"
#endif
#include <Windows.h>
#include "MagicStar/Native/ManagedRakLab.h"
#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/Bedrock.h"
#include "mc/network/RemoteConnector.h"
#ifdef MAGICSTAR_LOOPBACK_ICE
#include "mc/deps/nether_net/ServerNegotiator.h"
#endif
#include "mc/network/ServerNetworkHandler.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/storage/LevelData.h"
#include <algorithm>
#include <fstream>
#include <thread>
#endif
#if __has_include("mc/deps/certificates/WebKey.h")
#include "mc/deps/certificates/WebKey.h"
#endif
#include "mc/deps/json/Value.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/NetworkSystem.h"
#include "RakFlushQueue.h"
#include "MagicStar/Native/RakLabAdmission.h"
#include "msrak.h"

#include <array>
#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include <string>

namespace magicstar::lab {

#if MAGICSTAR_MANAGED_RAKNET_LAB
// No import dependency on the Go DLL. Missing exports must leave the stock
// server usable, including when the secondary transport is disabled.
static decltype(&::MSListenIPv4) MSListenIPv4;
static decltype(&::MSStop) MSStop;
static decltype(&::MSSetServerStatus) MSSetServerStatus;
static decltype(&::MSClaimAvailable) MSClaimAvailable;
static decltype(&::MSCompleted) MSCompleted;
static decltype(&::MSDrop) MSDrop;
static decltype(&::MSRead) MSRead;
static decltype(&::MSEnqueue) MSEnqueue;

static bool loadTransport(std::filesystem::path const& path) {
    // Go owns runtime threads for process lifetime. Do not call FreeLibrary.
    const auto dll = LoadLibraryExW(path.c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dll) return false;
#define MS_RESOLVE(name) if (!(name = reinterpret_cast<decltype(name)>(GetProcAddress(dll, #name)))) return false
    MS_RESOLVE(MSListenIPv4);
    MS_RESOLVE(MSStop);
    MS_RESOLVE(MSSetServerStatus);
    MS_RESOLVE(MSClaimAvailable);
    MS_RESOLVE(MSCompleted);
    MS_RESOLVE(MSDrop);
    MS_RESOLVE(MSRead);
    MS_RESOLVE(MSEnqueue);
#undef MS_RESOLVE
    return true;
}
static ListenerLifetime lifetime;
static ll::mod::NativeMod* ownerMod;
static std::string configuredName;
static std::string joinAddress;
#ifdef MAGICSTAR_LEGACY_DISCOVERY
static CompatibilityPolicy compatibility;
#endif
#endif

// Only this leaf handles the RakNet game-packet marker. All inner bytes,
// including encrypted batches, belong to the BDS peer chain.
class ManagedRakPeer final : public NetworkPeer {
    static constexpr int MaxFrame = 4 << 20;
    const uint64_t generation;
    std::unique_ptr<char[]> buffer = std::make_unique_for_overwrite<char[]>(MaxFrame);
    std::mutex reader;
    enum class ReadStage { Attaching, Settings, Batches };
    ReadStage stage = ReadStage::Attaching;
    std::weak_ptr<CompressedNetworkPeer> compression;
    RakFlushQueue writes;
#if MAGICSTAR_MANAGED_RAKNET_LAB
    std::atomic_flag received{}, sent{};

    void observe(std::atomic_flag& once, const char* stage) noexcept {
        if (once.test_and_set(std::memory_order_relaxed)) return;
        try {
            ownerMod->getLogger().info(
                "MagicStar dual_transport status={} generation={}", stage, generation);
        } catch (...) {}
    }
#endif

public:
    explicit ManagedRakPeer(uint64_t id) : generation(id) {}
    ~ManagedRakPeer() override { MSDrop(generation); }

    void beginSettings(std::weak_ptr<CompressedNetworkPeer> codec) {
        std::scoped_lock lock(reader);
        compression = std::move(codec);
        stage = ReadStage::Settings;
    }

    void sendPacket(std::string const& batch, Reliability, Compressibility) override {
        if (batch.empty() || batch.size() >= MaxFrame) {
            MSDrop(generation);
            return;
        }
        std::string frame;
        frame.reserve(batch.size() + 1);
        frame.push_back(static_cast<char>(0xfe));
        frame.append(batch);
        if (!writes.submit([&] { return MSEnqueue(generation, frame.data(), static_cast<int>(frame.size())); })) {
            MSDrop(generation);
        }
    }

    void completeWrites(int64_t completed, auto stillCurrent) {
#if MAGICSTAR_MANAGED_RAKNET_LAB
        if (completed > 0) observe(sent, "first_raknet_write");
#endif
        writes.pump(completed, stillCurrent);
    }

    DataStatus _receivePacket(std::string& batch, PacketRecvTimepointPtr const& timestamp) override {
        std::scoped_lock lock(reader);
        if (stage == ReadStage::Attaching) return DataStatus::NoData;
        const auto count = MSRead(generation, buffer.get(), MaxFrame);
        if (count == 0) return DataStatus::NoData;
        if (count < 2 || static_cast<unsigned char>(buffer[0]) != 0xfe) return DataStatus::BrokenData;
        if (stage == ReadStage::Settings) {
            // Select the native codec on its own receive path, before handing
            // the first request to BDS or allowing a settings reply to queue.
            if (usesFixedBatchCodec({buffer.get(), static_cast<size_t>(count)})) {
                auto codec = compression.lock();
                if (!codec || codec->mCompressionEnabled) {
                    MSDrop(generation);
                    return DataStatus::BrokenData;
                }
                codec->mHybridCompressionEnabled = false;
            }
            stage = ReadStage::Batches;
        }
        batch.assign(buffer.get() + 1, count - 1);
        if (timestamp) *timestamp = std::chrono::steady_clock::now();
#if MAGICSTAR_MANAGED_RAKNET_LAB
        observe(received, "first_native_read");
#endif
        return DataStatus::HasData;
    }

    NetworkStatus getNetworkStatus() const override { return {}; }
    bool isLocal() const override { return false; }
    bool isLan() const override { return false; }
    bool isEncrypted() const override { return false; }
    void update() override {}
    void flush(std::function<void()>&& callback) override {
        if (!writes.schedule(std::move(callback))) MSDrop(generation);
    }
};

enum class State { Idle, Attached, Retired, Unconfirmed, Busy, Draining };

// Construct, pump and stop on one BDS network scheduler before owner teardown.
// A slot borrows the listener. A stale close never goes to mRemoteConnector.
class RakNetSlot final {
    NetworkIdentifier id{NetworkIdentifier::INVALID_ID()};
    NetworkSystem& network;
    uint64_t generation{};
    std::weak_ptr<ManagedRakPeer> leaf;
    std::weak_ptr<BatchedNetworkPeer> batch;
    bool busy{};
    bool quarantined{};
    RakCloseDrain drain;

    enum class Route { Gone, Exact, Unknown };

    Route route() {
        auto expected = leaf.lock();
        std::scoped_lock lock(*network.mConnectionsMutex);
        const auto* connection = network.getConnectionFromId(id);
        if (!connection) return Route::Gone;
        if (!expected) return Route::Unknown;
        auto batched = connection->mBatchedPeer.lock();
        if (!batched) return Route::Unknown;
        bool sawBatch = false;
        auto peer = connection->mPeer;
        for (int depth = 0; peer && depth < 16; ++depth, peer = peer->mPeer) {
            if (peer.get() == batched.get() &&
                !peer.owner_before(batched) && !batched.owner_before(peer)) sawBatch = true;
            if (sawBatch && peer.get() == expected.get() &&
                !peer.owner_before(expected) && !expected.owner_before(peer)) {
                if (batch.owner_before(batched) || batched.owner_before(batch)) return Route::Unknown;
                return Route::Exact;
            }
        }
        return Route::Unknown;
    }

    State retire() {
        MSDrop(generation);
        generation = 0;
        quarantined = false;
        drain = {};
        leaf.reset();
        batch.reset();
        return State::Retired;
    }

    State quarantine() noexcept {
        if (!quarantined && generation) MSDrop(generation);
        quarantined = true;
        return State::Unconfirmed;
    }

public:
    explicit RakNetSlot(NetworkSystem& owner) : network(owner) {}
    RakNetSlot(RakNetSlot const&) = delete;
    RakNetSlot& operator=(RakNetSlot const&) = delete;

    void disconnect(NetworkSystem& owner, NetworkIdentifier const& source,
                    std::shared_ptr<BatchedNetworkPeer> const& expected) noexcept try {
        if (&owner != &network || !generation || !expected || source.mGuid.g != id.mGuid.g ||
            source.mGuid.systemIndex != id.mGuid.systemIndex) return;
        auto current = batch.lock();
        if (current.get() == expected.get() && !current.owner_before(expected) &&
            !expected.owner_before(current) && route() == Route::Exact) MSDrop(generation);
    } catch (...) { quarantine(); }

    uint64_t reservedGuid() const noexcept { return generation ? id.mGuid.g : 0; }

    State pump(uint64_t listener, uint64_t* reserved, int count) noexcept try {
        if (busy) return State::Busy;
        busy = true;
        struct Reset { bool& flag; ~Reset() { flag = false; } } reset{busy};
        if (generation) {
            const auto current = route();
            if (current == Route::Gone) return retire();
            if (current != Route::Exact || quarantined) return quarantine();
            const auto completed = MSCompleted(generation);
            if (completed >= 0) {
                auto active = leaf.lock();
                if (!active) return quarantine();
                active->completeWrites(completed, [&] {
#if MAGICSTAR_MANAGED_RAKNET_LAB
                    if (lifetime.closed()) return false;
#endif
                    return route() == Route::Exact && MSCompleted(generation) >= 0;
                });
                return State::Attached;
            }
            switch (drain.advance(std::chrono::steady_clock::now())) {
            case RakCloseDrain::Action::Wait: return State::Draining;
            case RakCloseDrain::Action::Quarantine: return quarantine();
            case RakCloseDrain::Action::Notify: break;
            }
            // This is a transport-loss notification, never a player kick or
            // an application handshake. Native teardown may re-enter pump().
#if MAGICSTAR_MANAGED_RAKNET_LAB
            if (lifetime.closed()) return State::Draining;
#endif
            network.onConnectionClosed(id, Connection::DisconnectFailReason::ConnectionLost,
                                       {}, {}, true, Json::Value{});
            switch (route()) {
            case Route::Gone: return retire();
            case Route::Exact: return State::Draining;
            case Route::Unknown: return quarantine();
            }
            return quarantine();
        }
        uint64_t guid{};
        generation = MSClaimAvailable(listener, reserved, count, &guid);
        if (!generation) return State::Idle;
        if (!guid || guid == UINT64_MAX || std::find(reserved, reserved + count, guid) != reserved + count)
            return retire();
        id.mType = NetworkIdentifier::Type::RakNet;
        id.mGuid = RakNet::RakNetGUID(guid, 0);
        if (route() != Route::Gone) return retire();
        auto accepted = std::make_shared<ManagedRakPeer>(generation);
        leaf = accepted;
        if (MSCompleted(generation) < 0) return retire();
#if MAGICSTAR_MANAGED_RAKNET_LAB
        if (lifetime.closed()) return retire();
#endif
#ifdef MAGICSTAR_LEGACY_DISCOVERY
        if (!network.onNewIncomingConnection(id, std::shared_ptr<NetworkPeer>(accepted)))
#else
        if (!network.onNewIncomingConnection(id, std::shared_ptr<NetworkPeer>(accepted), std::nullopt))
#endif
            return route() == Route::Gone ? retire() : quarantine();
        std::weak_ptr<CompressedNetworkPeer> compression;
        {
            std::scoped_lock lock(*network.mConnectionsMutex);
            if (const auto* connection = network.getConnectionFromId(id)) {
                batch = connection->mBatchedPeer;
                compression = connection->mCompressedPeer;
            }
        }
        if (route() != Route::Exact) return quarantine();
        accepted->beginSettings(std::move(compression));
        return State::Attached;
    } catch (...) {
        // A throwing flush callback still needs a normal loss notification
        // if the next tick can prove ownership. The drain guards repeats.
        if (generation) MSDrop(generation);
        return State::Unconfirmed;
    }
};

constexpr size_t MaxManagedPeers = 128;

class RakNetSlots final {
    NetworkSystem& network;
    std::deque<RakNetSlot> peers;
    const uint64_t listener;

public:
    __declspec(dllexport) RakNetSlots(NetworkSystem& owner, uint16_t port, uint16_t advertised,
                                    uint16_t* protocols, int count, std::string host)
        : network(owner),
          listener(MSListenIPv4(port, advertised, protocols, count, host.data(), static_cast<int>(host.size()))) {}
#if !MAGICSTAR_MANAGED_RAKNET_LAB
    // In the resident DLL only ListenerLifetime stops Go, outside loader lock.
    __declspec(dllexport) ~RakNetSlots() { if (listener) MSStop(listener); }
#endif
    uint64_t token() const noexcept { return listener; }

    void pump(auto observe) {
        std::array<uint64_t, MaxManagedPeers> reserved;
        int count = 0;
        // Finish every native teardown before claiming replacements. A dropped
        // UDP connection can still own a native route for several ticks.
        for (size_t i = 0; i < peers.size(); ++i) {
            if (!peers[i].reservedGuid()) continue;
#if MAGICSTAR_MANAGED_RAKNET_LAB
            if (lifetime.closed()) return;
#endif
            observe(i, peers[i].pump(listener, reserved.data(), count));
            if (auto guid = peers[i].reservedGuid()) reserved[count++] = guid;
        }
        for (size_t i = 0; i < MaxManagedPeers; ++i) {
#if MAGICSTAR_MANAGED_RAKNET_LAB
            if (lifetime.closed()) return;
#endif
            if (i == peers.size()) peers.emplace_back(network);
            auto& slot = peers[i];
            if (slot.reservedGuid()) continue;
            const auto state = slot.pump(listener, reserved.data(), count);
            if (state == State::Idle) break;
            observe(i, state);
            if (auto guid = slot.reservedGuid()) reserved[count++] = guid;
        }
    }
#if !MAGICSTAR_MANAGED_RAKNET_LAB
    __declspec(dllexport) void pump() { pump([](size_t, State) {}); }
#endif

    void disconnect(NetworkSystem& owner, NetworkIdentifier const& source,
                    std::shared_ptr<BatchedNetworkPeer> const& expected) noexcept {
        for (auto& peer : peers) peer.disconnect(owner, source, expected);
    }
};

#if MAGICSTAR_MANAGED_RAKNET_LAB
namespace {
std::atomic<bool> armed{};
// Written before armed is published. No live port changes while a listener exists.
std::uint16_t serverPort{};
std::atomic_flag pumping{};
std::optional<RakNetSlots> slots;
std::atomic<NetworkSystem*> boundOwner{};
RemoteConnector* primary{};
std::thread::id scheduler;
std::array<State, MaxManagedPeers> previous{};

struct PumpGuard {
    ~PumpGuard() { pumping.clear(); }
};

#ifdef MAGICSTAR_LOOPBACK_ICE
using Peer = webrtc::PeerConnectionInterface;
using Answer = brstd::move_only_function<void(Bedrock::Result<webrtc::scoped_refptr<Peer>, NetherNet::ESessionError>)>;

// LeviLamina's High priority handler adds public STUN endpoints before the
// native answer. A loopback-only socket cannot gather public candidates.
LL_TYPE_INSTANCE_HOOK(
    LoopbackAnswer, ll::memory::HookPriority::Low, NetherNet::ServerNegotiator,
    &NetherNet::ServerNegotiator::$createAnswer, void, Peer::RTCConfiguration const& config,
    NetherNet::ConnectRequest const& offer, Answer&& complete
) {
    auto& servers = const_cast<Peer::RTCConfiguration&>(config).servers.get();
    if (!armed || lifetime.closed() || servers.size() != 2 ||
        servers[0].uri != "stun:stun.l.google.com:19302" || servers[1].uri != "stun:stun.miwifi.com:3478" ||
        !servers[0].urls.empty() || !servers[1].urls.empty())
        return origin(config, offer, std::move(complete));
    struct Restore {
        Peer::IceServers& servers;
        Peer::IceServers saved;
        ~Restore() { servers.swap(saved); }
    } restore{servers, {}};
    servers.swap(restore.saved);
    origin(config, offer, std::move(complete));
}
#endif

void runSlots(NetworkSystem& network) noexcept {
    if (!armed || lifetime.closed() || pumping.test_and_set()) return;
    PumpGuard release;
    try {
#ifndef MAGICSTAR_LEGACY_DISCOVERY
        auto& plugin = MagicStar::getInstance();
        auto callback = plugin.enterNativeCallback();
        if (!callback || lifetime.closed()) return;
#endif
        const auto active = ll::service::getNetworkSystem();
        if (!active || &*active != &network) return;
        auto& logger = ownerMod->getLogger();
        auto* connector = network.mRemoteConnector.get();
        if (!slots) {
            if (!connector || !connector->isServer()) return;
            if (connector->getNetworkIdentifier().mType != NetworkIdentifier::Type::NetherNet) {
                seal();
                logger.warn("MagicStar dual_transport status=unavailable reason=primary_not_nethernet");
                return;
            }
            boundOwner = &network;
            primary = connector;
            scheduler = std::this_thread::get_id();
            constexpr std::array series126{924, 944, 975, 1001, 2168, 2193, 2225};
            std::array<uint16_t, kP120Protocols.size() + packet_adapters::kP121SupportedProtocols.size() + series126.size()> protocols{backend::kProtocol};
            int count = 1;
            uint16_t advertised = backend::kProtocol;
            auto includeReady = [&](int protocol) {
                if (protocol == backend::kProtocol) return;
#ifdef MAGICSTAR_LEGACY_DISCOVERY
                if (!compatibility.allows(protocol, backend::kProtocol)) return;
#else
                if (!plugin.IsLatestLoginProtocolReady(protocol)) return;
                if (protocol == 2193) advertised = 2193;
#endif
                protocols[count++] = static_cast<uint16_t>(protocol);
            };
            for (int protocol : kP120Protocols) includeReady(protocol);
            for (int protocol : packet_adapters::kP121SupportedProtocols) includeReady(protocol);
            for (int protocol : series126) includeReady(protocol);
#ifdef MAGICSTAR_LEGACY_DISCOVERY
            const auto& host = joinAddress;
#else
            char address[16]{};
            const auto length = GetEnvironmentVariableA("MAGICSTAR_RAKNET_IPV4", address, sizeof(address));
            std::string host = joinAddress;
            if (length >= sizeof(address) || (!length && GetLastError() != ERROR_ENVVAR_NOT_FOUND)) {
                seal();
                logger.warn("MagicStar dual_transport status=unavailable reason=invalid_bind_address");
                return;
            }
            if (length) host.assign(address, length);
#endif
            slots.emplace(network, serverPort, advertised, protocols.data(), count, host);
            if (!lifetime.publish(slots->token(), MSStop)) {
                logger.warn("MagicStar dual_transport status=unavailable reason=secondary_start primary=unchanged "
                            "check UDP port={} and the configured local IPv4 address", serverPort);
                return;
            }
            logger.info("MagicStar dual_transport status={} port={} advertised={} protocols={} slots=dynamic",
                        host == "127.0.0.1" ? "loopback_bound" : "ipv4_bound", serverPort, advertised, count);
        }
        if (boundOwner != &network || primary != connector || scheduler != std::this_thread::get_id()) {
            seal();
            logger.warn("MagicStar dual_transport status=cleanup_pending reason=owner_changed");
            return;
        }
        if (lifetime.closed()) return;
        const auto observe = [&](size_t i, State state) {
            if (state == previous[i]) return;
            previous[i] = state;
            if (state == State::Attached) logger.info("MagicStar dual_transport status=peer_attached slot={}", i);
            if (state == State::Draining) logger.info("MagicStar dual_transport status=peer_draining slot={}", i);
            if (state == State::Retired) logger.info("MagicStar dual_transport status=peer_retired slot={}", i);
            if (state == State::Unconfirmed)
                logger.warn("MagicStar dual_transport status=cleanup_pending reason=route_unconfirmed slot={}", i);
        };
        slots->pump(observe);
    } catch (...) {
        seal();
        try {
            ownerMod->getLogger().warn(
                "MagicStar dual_transport status=cleanup_pending reason=network_callback_exception");
        } catch (...) {}
    }
}

LL_TYPE_INSTANCE_HOOK(
    ManagedNetworkEvents, ll::memory::HookPriority::Normal, NetworkSystem,
    &NetworkSystem::runEvents, void, bool critical
) {
    origin(critical);
    runSlots(*this);
}
} // namespace

#ifdef MAGICSTAR_LEGACY_DISCOVERY
void arm(ll::mod::NativeMod& mod, const CompatibilityPolicy& policy, const NetherNetBinding& binding,
         unsigned short port) noexcept {
#else
void arm(const std::string& bindAddress) noexcept {
#endif
    if (armed || lifetime.closed()) return;
    try {
#ifdef MAGICSTAR_LEGACY_DISCOVERY
        compatibility = policy;
        joinAddress = binding.address;
        configuredName = binding.name;
#else
        auto& mod = MagicStar::getInstance().getSelf();
        std::ifstream properties("server.properties");
        const auto binding = netherNetBinding(properties);
        if (!binding) {
            mod.getLogger().warn("MagicStar dual_transport status=unavailable reason=server_properties "
                                 "requires transport=nethernet, online-mode=true, explicit allow-list and server-port");
            return;
        }
        const auto port = binding->port;
        joinAddress = bindAddress;
        configuredName = binding->name;
#endif
        if (!loadTransport(std::filesystem::absolute(mod.getModDir() / "msrak.dll")) ||
            ManagedNetworkEvents::hook() != 0) {
            seal();
            mod.getLogger().warn("MagicStar dual_transport status=unavailable reason=transport_dependency");
            return;
        }
        ownerMod = &mod;
#ifdef MAGICSTAR_LOOPBACK_ICE
#ifdef MAGICSTAR_LEGACY_DISCOVERY
        const bool localOnly = binding.explicitLoopback;
#else
        const bool localOnly = binding->explicitLoopback;
#endif
        if (localOnly) {
            if (LoopbackAnswer::hook() == 0)
                mod.getLogger().info("MagicStar loopback ICE: host candidates for default STUN");
            else
                mod.getLogger().warn("MagicStar loopback ICE hook unavailable, leaving native gathering unchanged");
        }
#endif
        serverPort = port;
        armed = true;
#ifdef MAGICSTAR_TESTED_RAKNET_PAIR
        mod.getLogger().info("MagicStar managed_raknet {}", MAGICSTAR_TESTED_RAKNET_PAIR);
#endif
        mod.getLogger().info("MagicStar dual_transport status=awaiting_native_events");
    } catch (...) {
        seal();
    }
}

void seal() noexcept {
    // The stopping event may run outside the network scheduler. Close only
    // our UDP listener here. BDS owns leaveGameSync and the native table.
    lifetime.seal([](uint64_t token) { MSStop(token); });
}

bool ownsListener() noexcept { return armed.load(); }
bool hasActiveListener() noexcept { return lifetime.token() != 0; }

void publishServerStatus(Level& level) noexcept {
    const auto token = lifetime.token();
    if (!token) return;
    if (auto handler = ll::service::getServerNetworkHandler()) {
        // 26.32 can publish an empty handler name even for a named server.
        auto& runtimeName = handler->mServerName.get();
        auto& name = runtimeName.empty() ? configuredName : runtimeName;
        auto& world = level.getLevelData().mLevelName.get();
        // Go copies the bounded text while the server thread owns this snapshot.
        MSSetServerStatus(token, level.getActivePlayerCount(), handler->mMaxNumPlayers,
                          static_cast<int>(level.getDefaultGameType()),
                          name.data(), static_cast<int>(std::min<std::size_t>(name.size(), 256)),
                          world.data(), static_cast<int>(std::min<std::size_t>(world.size(), 256)));
    }
}

Disconnect interceptDisconnect(NetworkSystem& network, NetworkIdentifier const& source,
                         std::shared_ptr<BatchedNetworkPeer> const& expected) noexcept {
    if (boundOwner != &network || source.mType != NetworkIdentifier::Type::RakNet) return Disconnect::Stock;
    if (lifetime.closed()) return Disconnect::Handled;
    if (pumping.test_and_set()) return Disconnect::Retry;
    PumpGuard release;
    if (slots) slots->disconnect(network, source, expected);
    return Disconnect::Handled;
}
#endif
} // namespace magicstar::lab
