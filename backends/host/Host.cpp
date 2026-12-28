#include "MagicStar/BackendProfile.h"
#include "MagicStar/Native/BackendAbiValidator.h"
#include "MagicStar/Native/ResidentHooks.h"
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/Translation/Session.h"
#include "ll/api/io/Logger.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/mod/RegisterHelper.h"
#include "ll/api/service/Bedrock.h"
#include "mc/network/BatchedNetworkPeer.h"
#include "mc/network/IPacketHandlerDispatcher.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/NetworkSystem.h"
#include "mc/network/packet/RequestNetworkSettingsPacket.h"

#include <Windows.h>
#include <atomic>
#include <fstream>
#include <unordered_map>

namespace magicstar::host {
namespace {
using namespace translation;
using Peer = BatchedNetworkPeer;
using Status = NetworkPeer::DataStatus;
using native::NetworkHook;

std::atomic<std::shared_ptr<const Definitions>> definitions;
TranslationCache cache(24U * 1024U * 1024U);

std::shared_ptr<const Definitions> loadDefinitions(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream || stream.tellg() != 72860) return {};
    std::string encoded(72860, '\0');
    stream.seekg(0);
    if (!stream.read(encoded.data(), encoded.size()) ||
        native::Sha256Lowercase(encoded) != "1e7e585257e8f57e4bf29f8c84f8b43683b007772ace91355302f0a22897d247") return {};
    return readDefinitions(encoded);
}

struct Connection {
    std::weak_ptr<Peer> peer;
    std::shared_ptr<Session> session;
};

// The weak owner, not a recyclable network address, identifies a connection
// generation. A callback keeps its own session alive across the native call.
class Connections {
public:
    bool bind(const std::shared_ptr<Peer>& peer, Route route) {
        std::scoped_lock guard(mutex);
        std::erase_if(records, [](auto const& row) { return row.second.peer.expired(); });
        if (records.size() >= 512) return false;
        auto session = std::make_shared<Session>(route, definitions.load(), native::Sha256Lowercase, &cache);
        return records.try_emplace(peer.get(), Connection{peer, std::move(session)}).second;
    }
    std::shared_ptr<Session> find(Peer* peer) {
        std::scoped_lock guard(mutex);
        auto it = records.find(peer);
        if (it == records.end()) return {};
        if (it->second.peer.expired()) {
            records.erase(it);
            return {};
        }
        return it->second.session;
    }
private:
    std::mutex mutex;
    std::unordered_map<Peer*, Connection> records;
};

Connections connections;
std::atomic<bool> accepting{};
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
    if (!accepting || !packet || packet->getId() != MinecraftPacketIds::RequestNetworkSettings ||
        packet->mSenderSubId != SubClientId::PrimaryClient)
        return origin(dispatcher, source, callback, packet);

    auto& request = static_cast<RequestNetworkSettingsPacket&>(*packet);
    const Route route{backend::kProtocol, request.mClientNetworkVersion};
    if (!route.known() || route.native()) return origin(dispatcher, source, callback, packet);
    auto network = ll::service::getNetworkSystem();
    if (!network) return origin(dispatcher, source, callback, packet);
    auto connection = network->getConnectionFromId(source);
    if (!connection) return origin(dispatcher, source, callback, packet);
    auto peer = connection->mBatchedPeer.lock();
    if (!peer || !connections.bind(peer, route)) return;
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
    const auto status = origin(bytes, timepoint);
    if (status != Status::HasData) return status;
    auto session = connections.find(this);
    if (!session) return status;
    const auto header = Frame::primary(bytes);
    try {
        const auto result = session->receive(bytes);
        if (result == Action::Pass || result == Action::Replace) return status;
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
    auto session = connections.find(this);
    if (!session) return origin(bytes, reliability, compression);
    const auto frame = Frame::primary(bytes);
    if (!frame) { session->fail(); return; }
    try {
        auto output = session->prepare(*frame);
        if (output.packet.action == Action::Omit) return;
        if (output.packet.action == Action::Pass || output.packet.action == Action::Replace) {
            for (const auto& pending : output.before) origin(pending, reliability, compression);
            origin(output.packet.action == Action::Pass ? bytes : output.packet.bytes, reliability, compression);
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
        // Incomplete routes are opt-in during isolated compatibility testing.
        char testing[16]{};
        if (GetEnvironmentVariableA("MAGICSTAR_HOST_LAB", testing, sizeof(testing)) != 8 ||
            std::string_view(testing, 8) != "isolated") {
            logger.info("MagicStar host ready protocol={} mode=native", backend::kProtocol);
            return true;
        }
        auto world = loadDefinitions(mod.getConfigDir() / "start-game.definitions");
        if (!world) {
            logger.error("MagicStar missing or mismatched vanilla start-game definitions");
            return false;
        }
        definitions.store(std::move(world));
        dispatcherAddress = native::resolveRequestSettingsDispatcher(logger);
        if (!dispatcherAddress ||
            hooks.ensure(NetworkHook::IngressReceive, [] { return Inbound::hook(); }) ||
            hooks.ensure(NetworkHook::SingleSend, [] { return Outbound::hook(); }) ||
            hooks.ensure(NetworkHook::RequestSettings, [] { return Settings::hook(); })) {
            logger.error("MagicStar network hook installation failed");
            return false;
        }
        accepting = true;
        logger.info("MagicStar host ready protocol={} mode=isolated", backend::kProtocol);
        return true;
    }
    bool disable() { accepting = false; return true; }
    bool unload() { return !hooks.mayHavePublished(); }
private:
    native::ResidentHooks hooks;
    ll::mod::NativeMod& mod = *ll::mod::NativeMod::current();
};
} // namespace magicstar::host

LL_REGISTER_MOD(magicstar::host::Host, magicstar::host::Host::instance());
