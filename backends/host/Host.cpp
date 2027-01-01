#include "Connection.h"
#ifdef MAGICSTAR_MANAGED_NETHERNET
#include "NetherNet.h"
#endif
#ifdef MAGICSTAR_LEGACY_DISCOVERY
#include "Discovery.h"
#endif
#include "MagicStar/BackendProfile.h"
#include "MagicStar/Native/BackendAbiValidator.h"
#include "MagicStar/Native/LocalWorld.h"
#include "MagicStar/Native/P1219xLoginShape.h"
#include "MagicStar/Native/P121WindowsLogin.h"
#include "MagicStar/Native/RuntimeConfig.h"
#include "MagicStar/Native/VanillaDefinitions.h"
#include "MagicStar/PacketAdapters/Common/LegacyInitialLoading.h"
#include "MagicStar/Translation/Session.h"
#include "ll/api/io/Logger.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/mod/RegisterHelper.h"
#include "ll/api/service/Bedrock.h"
#include "mc/network/BatchedNetworkPeer.h"
#include "mc/network/CompressedNetworkPeer.h"
#include "mc/network/IPacketHandlerDispatcher.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/NetworkSystem.h"
#include "mc/network/packet/RequestNetworkSettingsPacket.h"
#if __has_include("mc/network/packet/PlayerListPacketPayload.h") && __has_include("mc/network/packet/AddPlayerPacketPayload.h")
#include "mc/network/packet/AddPlayerPacketPayload.h"
#include "mc/world/actor/player/PlayerListEntry.h"
#define MAGICSTAR_CEREAL_PLAYERS 1
#endif

#include <atomic>
#include <unordered_map>

namespace magicstar::host {
namespace {
using namespace translation;
using Peer = BatchedNetworkPeer;
using Status = NetworkPeer::DataStatus;
using native::NetworkHook;

struct HostSettings {
    CompatibilityPolicy policy;
    std::shared_ptr<const Definitions> definitions;
    std::shared_ptr<TranslationCache> cache;
};
std::atomic<std::shared_ptr<const HostSettings>> settings;

// The modern writer stops at UwpDeprecated, leaving an incomplete #63
// (or a missing final platform in #12) before the batched send hook runs.
// Normalize presentation records at construction. Never change the player,
// the signed login or a packet already shared by multiple recipients.
#if defined(MAGICSTAR_CEREAL_PLAYERS)
void presentWindows(auto& presentation) {
    if (presentation.mBuildPlatform != BuildPlatform::UwpDeprecated) return;
    const auto config = settings.load();
    if (config && (config->policy.enable120 || config->policy.enable121))
        presentation.mBuildPlatform = BuildPlatform::Win32;
}

using RosterCtor = void* (PlayerListEntry::*)(Player const&);
LL_TYPE_INSTANCE_HOOK(
    RosterEntry, ll::memory::HookPriority::Normal, PlayerListEntry,
    static_cast<RosterCtor>(&PlayerListEntry::$ctor), void*, Player const& player
) {
    auto result = origin(player);
    if (result == this) presentWindows(*this);
    return result;
}

using ActorCtor = void* (AddPlayerPacketPayload::*)(Player&);
LL_TYPE_INSTANCE_HOOK(
    PlayerAppearance, ll::memory::HookPriority::Normal, AddPlayerPacketPayload,
    static_cast<ActorCtor>(&AddPlayerPacketPayload::$ctor), void*, Player& player
) {
    auto result = origin(player);
    if (result == this) presentWindows(*this);
    return result;
}
#endif

bool installPlayerPresentation(native::ResidentHooks& hooks) {
    if constexpr (backend::kProtocol < 2168) return true;
#if defined(MAGICSTAR_CEREAL_PLAYERS)
    return !hooks.ensure(NetworkHook::PlayerListEntry, [] { return RosterEntry::hook(); }) &&
           !hooks.ensure(NetworkHook::AddPlayerPayload, [] { return PlayerAppearance::hook(); });
#else
    static_assert(backend::kProtocol < 2168, "missing typed native player payloads");
    return false;
#endif
}

// Reusing an address after a disconnect cannot recover the old connection
// generation. The callback retains the exact owner across the native call.
class Connections {
public:
    bool bind(const std::shared_ptr<Peer>& peer, Route route, const HostSettings& config) {
        auto session = std::make_shared<Session>(route, config.definitions, native::Sha256Lowercase, config.cache);
        std::scoped_lock guard(mutex);
        std::erase_if(records, [](auto const& row) { return row.second->peer.expired(); });
        if (records.size() >= 512) return false;
        return records.try_emplace(peer.get(), std::make_shared<Connection>(peer, std::move(session))).second;
    }
    std::shared_ptr<Connection> find(Peer* peer) {
        std::scoped_lock guard(mutex);
        auto it = records.find(peer);
        if (it == records.end()) return {};
        if (it->second->peer.expired()) {
            records.erase(it);
            return {};
        }
        return it->second;
    }
private:
    std::mutex mutex;
    std::unordered_map<Peer*, std::shared_ptr<Connection>> records;
};

Connections connections;
std::uintptr_t dispatcherAddress{};
ll::io::Logger* log{};

// A locally rejected stack request already contains the client layout. Match
// only this exact call so concurrent native broadcasts still take their route.
struct ClientReply {
    Peer* peer;
    const std::string* frame;
    static inline thread_local ClientReply* current{};
    ClientReply* previous = current;
    ClientReply(Peer* target, const std::string& bytes) : peer(target), frame(&bytes) { current = this; }
    ~ClientReply() { current = previous; }
};

LL_STATIC_HOOK(
    Settings, ll::memory::HookPriority::High, dispatcherAddress, void,
    IPacketHandlerDispatcher const* dispatcher, NetworkIdentifier const& source,
    NetEventCallback& callback, std::shared_ptr<Packet>& packet
) {
#ifdef MAGICSTAR_MANAGED_NETHERNET
    if (!native::acceptsWorldPeer(source) && !nether::ownsLoopback(source)) return;
#else
    if (!native::acceptsWorldPeer(source)) return;
#endif
    if (!packet || packet->getId() != MinecraftPacketIds::RequestNetworkSettings ||
        packet->mSenderSubId != SubClientId::PrimaryClient)
        return origin(dispatcher, source, callback, packet);

    auto& request = static_cast<RequestNetworkSettingsPacket&>(*packet);
    const Route route{backend::kProtocol, request.mClientNetworkVersion};
    const auto config = settings.load();
    if (!config || !route.known() || !config->policy.allows(route.client, route.host))
        return origin(dispatcher, source, callback, packet);
    auto network = ll::service::getNetworkSystem();
    if (!network) return origin(dispatcher, source, callback, packet);
#ifdef MAGICSTAR_HOST_819
    // The 1.4 SDK has no getConnectionFromId. Hold the connection list lock
    // only while taking the strong reference, never through dispatch.
    std::shared_ptr<Peer> peer;
    std::shared_ptr<CompressedNetworkPeer> codec;
    {
        std::scoped_lock lock(network->mConnectionsMutex.get());
        for (auto const& connection : network->mConnections.get()) {
            if (connection && connection->mId.get() == source) {
                peer = connection->mBatchedPeer.lock();
                codec = connection->mCompressedPeer.lock();
                break;
            }
        }
    }
#else
    auto connection = network->getConnectionFromId(source);
    if (!connection) return origin(dispatcher, source, callback, packet);
    auto peer = connection->mBatchedPeer.lock();
    auto codec = connection->mCompressedPeer.lock();
#endif
    if (UsesFixedCompression(route.client) && (!codec || codec->mCompressionEnabled)) return;
    if (!peer || !connections.bind(peer, route, *config)) return;
    // 1.20.50 and earlier negotiate one codec and do not carry a per-batch tag.
    if (UsesFixedCompression(route.client)) codec->mHybridCompressionEnabled = false;
    log->info("MagicStar route host={} client={}", route.host, route.client);
    const auto owner = packet;
    struct Restore {
        RequestNetworkSettingsPacket& request;
        int client;
        ~Restore() { request.mClientNetworkVersion = client; }
    } restore{request, route.client};
    request.mClientNetworkVersion = route.host;
    origin(dispatcher, source, callback, packet);
}

LL_TYPE_INSTANCE_HOOK(
    Inbound, ll::memory::HookPriority::Normal, BatchedNetworkPeer,
    &BatchedNetworkPeer::$_receivePacket, NetworkPeer::DataStatus, std::string& bytes,
    std::shared_ptr<std::chrono::steady_clock::time_point> const& timepoint
) {
    native::pendingWindowsLogin.clear();
    auto binding = connections.find(this);
    if (binding && packet_adapters::NeedsLegacyInitialLoadingEnd(binding->session->route.client)) {
        auto ready = Connection::Loading::Ready;
        if (binding->legacyEnd.compare_exchange_strong(ready, Connection::Loading::Finished)) {
            // 685/686 send #113 but have no #312. Return the loading end
            // only on the next read, after BDS sees the client's own #113.
            bytes.assign(packet_adapters::kP2225InitialLoadingEndFrame);
            if (timepoint) *timepoint = std::chrono::steady_clock::now();
            return Status::HasData;
        }
    }
    const auto status = origin(bytes, timepoint);
#ifdef MAGICSTAR_MANAGED_NETHERNET
    if (status == Status::HasData && !nether::admit(this, bytes, binding && binding->session->route.client == 2259))
        return Status::BrokenData;
#endif
    if (status != Status::HasData || !binding) return status;
    if (connections.find(this) != binding) return Status::NoData;
    const auto& session = binding->session;
    const auto header = Frame::primary(bytes);
    try {
        const auto result = session->receive(bytes);
        if (result == Action::Pass || result == Action::Replace) {
            if (header->id == 113 && packet_adapters::NeedsLegacyInitialLoadingEnd(session->route.client)) {
                auto pending = Connection::Loading::Waiting;
                binding->legacyEnd.compare_exchange_strong(pending, Connection::Loading::Ready);
            }
            if (header->id != 1) return status;
            if constexpr (backend::kProtocol == 819) {
                // BDS 1.21.93 verifies the original signed chain itself.
                // Adapt only the outer envelope, never a token or identity.
                if (native::LegacyChainEnvelope(session->route.client) != native::ChainEnvelope::Direct) return status;
                const auto prefix = packet_adapters::InspectLoginPrefix(bytes, backend::kProtocol);
                if (prefix.status == packet_adapters::LoginFrameStatus::Ready &&
                    (native::login_shape::observe(bytes, prefix).shape != "chain_only" ||
                     native::login_shape::wrapLegacyChain(bytes, prefix))) return status;
            } else if (prepareLogin(*binding, bytes)) return status;
        }
        if (result == Action::Omit) return Status::NoData;
        if (result == Action::Reply) {
            const ClientReply reply(this, bytes);
            sendPacket(bytes, NetworkPeer::Reliability::ReliableOrdered, Compressibility::Compressible);
            return Status::NoData;
        }
    } catch (...) {}
    if (session->fail())
        log->warn("MagicStar rejected inbound client={} packet={}", session->route.client, header ? header->id : 0);
    return Status::BrokenData;
}

LL_TYPE_INSTANCE_HOOK(
    Outbound, ll::memory::HookPriority::Normal, BatchedNetworkPeer, &BatchedNetworkPeer::$sendPacket,
    void, std::string const& bytes, NetworkPeer::Reliability reliability, Compressibility compression
) {
    const auto reply = ClientReply::current;
    if (reply && reply->peer == this && reply->frame == &bytes) return origin(bytes, reliability, compression);
    auto binding = connections.find(this);
    if (!binding) return origin(bytes, reliability, compression);
    const auto& session = binding->session;
    const auto frame = Frame::primary(bytes);
    if (!frame) { session->fail(); return; }
    try {
        auto output = session->prepare(*frame);
        if (output.packet.action == Action::Omit) return;
        if (output.packet.action == Action::Pass || output.packet.action == Action::Replace) {
            for (const auto& pending : output.before) origin(pending, reliability, compression);
            origin(output.packet.action == Action::Pass ? bytes : output.packet.bytes, reliability, compression);
            if (!output.needsCommit(frame->id) || connections.find(this) != binding) return;
            session->sent(frame->id, output);
            if (frame->id == 143 || frame->id == 11 || frame->id == 162)
                log->info("MagicStar sent client={} packet={} bytes={}", session->route.client, frame->id, bytes.size());
            return;
        }
    } catch (...) {}
    if (session->fail())
        log->warn("MagicStar rejected outbound client={} packet={}", session->route.client, frame->id);
}
} // namespace

std::shared_ptr<Connection> findConnection(BatchedNetworkPeer* peer) { return connections.find(peer); }

class Host {
public:
    static Host& instance() {
        static Host host;
        return host;
    }

    bool load() { return true; }
    bool enable() {
        auto& logger = mod.getLogger();
        if (!native::validateBackendAbi(logger)) return false;
        log = &logger;
        const auto options = native::loadRuntimeConfig(mod.getConfigDir() / "config.json", logger);
        if (!options.compatibility.enable121 && !options.compatibility.enable126 && !options.compatibility.enable120) {
            logger.info("MagicStar host ready protocol={} mode=native", backend::kProtocol);
            return true;
        }
        auto config = std::make_shared<HostSettings>();
        config->policy = options.compatibility;
#if !MAGICSTAR_MANAGED_RAKNET_LAB && !defined(MAGICSTAR_MANAGED_NETHERNET)
        if (options.dualTransportRequested)
            logger.warn("MagicStar managed dual transport is unavailable on this loader");
#endif
        {
            config->definitions = native::loadDefinitions(mod.getConfigDir(), mod.getModDir());
            if (!config->definitions) {
                logger.error("MagicStar missing or mismatched vanilla world or item definitions");
                return false;
            }
            if (options.compatibility.enable121 && config->definitions->items.empty())
                logger.warn("MagicStar legacy-item-components.bin missing, no separate item components for protocols 685-766");
        }
        if (options.cacheMiB)
            config->cache = std::make_shared<TranslationCache>(std::size_t{1U << 20} * options.cacheMiB);
        dispatcherAddress = native::resolveRequestSettingsDispatcher(logger);
        if (!dispatcherAddress ||
            (backend::kProtocol != 819 && (options.compatibility.enable121 || options.compatibility.enable120) &&
                (!installLogin(hooks, mod.getModDir()) || !installPlayerPresentation(hooks))) ||
            hooks.ensure(NetworkHook::IngressReceive, [] { return Inbound::hook(); }) ||
            hooks.ensure(NetworkHook::SingleSend, [] { return Outbound::hook(); }) ||
            hooks.ensure(NetworkHook::RequestSettings, [] { return Settings::hook(); })) {
            logger.error("MagicStar network hook installation failed");
            return false;
        }
#ifdef MAGICSTAR_LEGACY_DISCOVERY
        if (!startDiscovery(mod, options))
            logger.warn("MagicStar discovery unavailable, check LegacyLogin.dll and the configured TCP port. "
                        "The primary BDS transport is unchanged.");
#endif
        settings.store(std::move(config));
#ifdef MAGICSTAR_MANAGED_NETHERNET
        if (options.dualTransportRequested && options.compatibility.allows(2259, backend::kProtocol))
            nether::start(mod, options);
#endif
        if (native::localWorldOnly()) logger.info("MagicStar local lab admission enabled");
        logger.info("MagicStar host ready protocol={} mode=shared", backend::kProtocol);
        return true;
    }
    bool disable() {
#ifdef MAGICSTAR_MANAGED_NETHERNET
        nether::stop();
#endif
        settings.store(nullptr);
#ifdef MAGICSTAR_LEGACY_DISCOVERY
        stopDiscovery();
#endif
        return true;
    }
    bool unload() { return !hooks.mayHavePublished(); }
private:
    native::ResidentHooks hooks;
    ll::mod::NativeMod& mod = *ll::mod::NativeMod::current();
};
} // namespace magicstar::host

LL_REGISTER_MOD(magicstar::host::Host, magicstar::host::Host::instance());
