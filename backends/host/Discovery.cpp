#include "Discovery.h"
#include "MagicStar/BackendProfile.h"
#include "MagicStar/Native/RuntimeConfig.h"
#if MAGICSTAR_MANAGED_RAKNET_LAB
#include "MagicStar/Native/ManagedRakLab.h"
#include "MagicStar/Native/RakLabAdmission.h"
#endif
#include "ll/api/event/EventBus.h"
#include "ll/api/event/server/ServerStoppingEvent.h"
#include "ll/api/event/world/ServerLevelTickEvent.h"
#include "ll/api/io/Logger.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/Bedrock.h"
#include "mc/deps/raknet/RakNetGUID.h"
#include "mc/deps/raknet/RakPeer.h"
#include "mc/network/ServerNetworkHandler.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/storage/LevelData.h"
#include "nlohmann/json.hpp"
#include "Companion.h"

#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace magicstar::host {
namespace {
using Start = int (*)(int, std::uint16_t, std::uint64_t);
using Update = int (*)(const char*, int, char*, int);
using Stop = void (*)();
enum class Mode { Inactive, RakNet, NetherNet };

// Only the level thread collects game state. A late callback from a
// previous enable must never publish into the replacement listener.
struct Publisher {
    std::mutex mutex;
    Update update{};
    Stop stop{};
    Mode mode{};
    std::string last;
    unsigned ticks{};

    void publish(Level& level) {
        std::scoped_lock guard(mutex);
        if (mode == Mode::Inactive || ticks++ % 20 != 0) return;
#if MAGICSTAR_MANAGED_RAKNET_LAB
        if (mode == Mode::NetherNet) lab::publishServerStatus(level);
#endif
        auto handler = ll::service::getServerNetworkHandler();
        if (!handler) return;
        const nlohmann::json status{
            {"name", handler->mServerName.get()}, {"level", level.getLevelData().mLevelName.get()},
            {"protocol", backend::kProtocol}, {"version", backend::kGameVersion},
            {"players", level.getActivePlayerCount()}, {"maxPlayers", handler->mMaxNumPlayers},
            {"gameType", static_cast<int>(level.getDefaultGameType())}};
        auto snapshot = status.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        if (snapshot == last || snapshot.size() > 16384) return;
        std::array<char, 400> pong{};
        const auto length = update(snapshot.data(), static_cast<int>(snapshot.size()),
                                   pong.data(), static_cast<int>(pong.size()));
        if (length < 0 || length > static_cast<int>(pong.size())) return;
        if (mode == Mode::RakNet) {
            auto peer = ll::service::getRakPeer();
            if (!peer || !length) return;
            peer->SetOfflinePingResponse(pong.data(), static_cast<unsigned>(length));
        }
        last = std::move(snapshot);
    }

    void close() {
        std::scoped_lock guard(mutex);
        if (mode == Mode::Inactive) return;
#if MAGICSTAR_MANAGED_RAKNET_LAB
        if (mode == Mode::NetherNet && lab::ownsListener()) lab::seal();
#endif
        stop();
        mode = Mode::Inactive;
    }
};
std::shared_ptr<Publisher> publisher;
ll::event::ListenerPtr onTick;
ll::event::ListenerPtr onStop;
} // namespace

void stopDiscovery() {
    if (!publisher) return;
    publisher->close();
    auto& bus = ll::event::EventBus::getInstance();
    if (onTick) bus.removeListener(onTick);
    if (onStop) bus.removeListener(onStop);
    onTick.reset();
    onStop.reset();
    publisher.reset();
}

bool startDiscovery(ll::mod::NativeMod& mod, const native::RuntimeConfig& options) {
    const bool modern = options.compatibility.allows(2259, backend::kProtocol);
    unsigned short joinPort = modern ? options.netherNetJoinPort : 0;
#if MAGICSTAR_MANAGED_RAKNET_LAB
    std::optional<lab::NetherNetBinding> binding;
    if (options.dualTransportRequested && modern) {
        std::ifstream properties("server.properties");
        binding = lab::netherNetBinding(properties);
        if (!binding) {
            mod.getLogger().warn("MagicStar dual_transport status=unavailable reason=server_properties "
                                 "requires transport=nethernet, online-mode=true, allow-list=true and server-port");
        } else if (binding->address == "0.0.0.0" || binding->address.find(':') != std::string::npos) {
            mod.getLogger().warn("MagicStar dual_transport status=unavailable reason=server_ip "
                                 "set server-ip to a specific local IPv4 address");
            binding.reset();
        } else if (const auto selected = binding->joinPort(joinPort)) {
            joinPort = *selected;
        } else {
            mod.getLogger().warn("MagicStar dual_transport status=unavailable reason=port_conflict "
                                 "netherNetJoinPort={} cannot use the native BDS ports", joinPort);
            return false;
        }
    }
#endif
    if (backend::kProtocol != 1001 && !joinPort) return true;
    if (publisher) return false;
    auto module = companion(mod.getModDir());
    if (!module) return false;
    auto start = reinterpret_cast<Start>(GetProcAddress(module, "MSStartDiscoveryV1"));
    auto current = std::make_shared<Publisher>();
    current->update = reinterpret_cast<Update>(GetProcAddress(module, "MSUpdateDiscoveryV1"));
    current->stop = reinterpret_cast<Stop>(GetProcAddress(module, "MSStopDiscoveryV1"));
    if (!start || !current->update || !current->stop) return false;

    std::uint64_t guid{};
    if constexpr (backend::kProtocol == 1001) {
        if (auto peer = ll::service::getRakPeer()) guid = peer->GetMyGUID().g;
    }
    const auto mode = static_cast<Mode>(start(backend::kProtocol, joinPort, guid));
    if (mode == Mode::Inactive) return true;
    if (mode != Mode::RakNet && mode != Mode::NetherNet) {
        mod.getLogger().warn("MagicStar discovery failed for port={} (check TCP bind address, port and operator identity)", joinPort);
        return false;
    }
    current->mode = mode;
    publisher = current;
    auto& bus = ll::event::EventBus::getInstance();
    onStop = bus.emplaceListener<ll::event::ServerStoppingEvent>(
        [current](ll::event::ServerStoppingEvent&) { current->close(); });
    onTick = bus.emplaceListener<ll::event::ServerLevelTickEvent>(
        [current](ll::event::ServerLevelTickEvent& event) { current->publish(event.level()); });
    if (!onStop || !onTick) {
        stopDiscovery();
        return false;
    }
#if MAGICSTAR_MANAGED_RAKNET_LAB
    if (binding && mode == Mode::NetherNet) lab::arm(mod, options.compatibility, *binding, joinPort);
#endif
    if (auto level = ll::service::getLevel()) current->publish(*level);
    if (mode == Mode::NetherNet)
        mod.getLogger().info("MagicStar NetherNet join discovery port={}", joinPort);
    else
        mod.getLogger().info("MagicStar supplying missing native RakNet status");
    return true;
}
} // namespace magicstar::host
