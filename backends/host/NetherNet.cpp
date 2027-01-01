#include "NetherNet.h"
#include "../../tools/managed_raknet/native/RakFlushQueue.h"
#include "Companion.h"
#include "MagicStar/BackendProfile.h"
#include "MagicStar/Native/RuntimeConfig.h"
#include "MagicStar/PacketAdapters/Common/LoginFrame.h"
#include "ll/api/event/EventBus.h"
#include "ll/api/event/server/ServerStoppingEvent.h"
#if __has_include("ll/api/event/world/ServerLevelTickEvent.h")
#include "ll/api/event/world/ServerLevelTickEvent.h"
#else
#include "ll/api/event/world/LevelTickEvent.h"
#endif
#include "ll/api/io/Logger.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/service/Bedrock.h"
#include "mc/deps/json/Value.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/NetworkSystem.h"
#include "mc/network/RemoteConnector.h"
#include "mc/network/ServerNetworkHandler.h"
#include "mc/world/level/Level.h"
#include <atomic>
#include <cstring>
#include <list>
#include <unordered_map>

#ifdef MAGICSTAR_HOST_819
// 1.4.4 declares the abstract base but exports none of its out-of-line
// virtuals. This DLL constructs only Channel, which overrides every slot.
// The base owns just the SDK's RAII peer storage and has no BDS handle.
NetworkPeer::~NetworkPeer() = default;
void NetworkPeer::update() {}
void NetworkPeer::flush(std::function<void()>&& callback) {
  if (callback) callback();
}
bool NetworkPeer::isLocal() const { return false; }
bool NetworkPeer::isEncrypted() const { return false; }
#endif

// These SDKs leave this value type's trivial constructor undefined. Only
// use the P2P alternative after the native ID round-trips its decimal form.
inline NetherNet::P2P::NetworkID::NetworkID() = default;
#ifdef MAGICSTAR_LEGACY_NETHER_ID
inline NetherNet::NetworkID::NetworkID() = default;
#endif

namespace magicstar::host::nether {
namespace {
#if __has_include("ll/api/event/world/ServerLevelTickEvent.h")
using TickEvent = ll::event::ServerLevelTickEvent;
constexpr std::string_view qualifiedTick = "ll::event::world::ServerLevelTickEvent";
#else
using TickEvent = ll::event::LevelTickEvent;
constexpr std::string_view qualifiedTick = "ll::event::world::LevelTickEvent";
#endif

// The pre-26.20 MSVC loaders include inline namespaces in the event ID.
// Clang omits them. Subscribe only once, using the loader's registered name.
template <typename Event>
ll::event::ListenerPtr listen(std::string_view qualified, auto callback) {
  auto &bus = ll::event::EventBus::getInstance();
  auto listener = ll::event::Listener<Event>::create(std::move(callback));
  if (bus.addListener<Event>(listener))
    return listener;
  if (ll::event::getEventId<Event>.name != qualified &&
      bus.addListener(listener, ll::event::EventIdView{qualified}))
    return listener;
  return {};
}

#ifdef MAGICSTAR_LEGACY_NETHER_ID
// Before LL 26.20 there is no constructor taking a NetherNet ID. Populate
// just its active variant, never the RakNet GUID of the primary connector.
struct PeerId final : NetworkIdentifier {
#ifdef MAGICSTAR_HOST_819
  explicit PeerId(const ::NetherNet::NetworkID &remote)
      : NetworkIdentifier{{}, {UINT64_MAX, UINT16_MAX}, {}, Type::NetherNet} {
#else
  explicit PeerId(const ::NetherNet::NetworkID &remote) : NetworkIdentifier{} {
#endif
    using P2P = ::NetherNet::P2P::NetworkID;
    mNetherNetId.emplace<P2P>().mUnk9df456 = std::get<P2P>(remote).mUnk9df456;
    mType = Type::NetherNet;
  }
};
#else
using PeerId = NetworkIdentifier;
#endif

struct Api {
#ifdef MAGICSTAR_EXTERNAL_NETHERNET
  int (*start)(uint16_t, uint16_t, const char *, int, uint16_t *);
#else
  int (*start)(uint16_t);
#endif
  void (*stop)();
  void (*status)(int, int);
  uint64_t (*claim)(uint64_t *);
  void (*drop)(uint64_t);
  int (*read)(uint64_t, void *, int);
  int64_t (*write)(uint64_t, const void *, int);
  int64_t (*sent)(uint64_t);
  int (*login)(uint64_t, const void *, int);
} api{};
ll::io::Logger *logger{};
std::atomic_bool active{};
std::atomic_flag pumping{};
ll::event::ListenerPtr onTick, onStop;
std::atomic_size_t registered{};

struct Channel final : NetworkPeer {
  enum class Stage { Attach, Settings, Login, Accepted, Closed };
  std::atomic<Stage> stage{Stage::Attach};
  const uint64_t generation;
  const uint64_t remote;
  lab::RakFlushQueue writes;
  static constexpr int limit = 4 << 20;
  std::unique_ptr<char[]> buffer =
      std::make_unique_for_overwrite<char[]>(limit);
  std::mutex reader;

  Channel(uint64_t g, uint64_t id) : generation(g), remote(id) {}
  ~Channel() override { close(); }
  void close() {
    if (stage.exchange(Stage::Closed) != Stage::Closed)
      api.drop(generation);
  }
  void sendPacket(std::string const &batch, Reliability,
                  Compressibility) override {
    // NetherNet batches are unprefixed. Use ordered delivery also for
    // packets eligible for loss, as the second channel cannot fragment.
    if (batch.empty() || batch.size() > limit || !writes.submit([&] {
          return api.write(generation, batch.data(),
                           static_cast<int>(batch.size()));
        }))
      close();
  }
  DataStatus _receivePacket(std::string &batch,
                            PacketRecvTimepointPtr const &timestamp) override {
    std::scoped_lock lock(reader);
    if (stage == Stage::Attach)
      return DataStatus::NoData;
    int count = api.read(generation, buffer.get(), limit);
    if (count <= 0)
      return DataStatus::NoData;
    batch.assign(buffer.get(), count);
    if (timestamp)
      *timestamp = std::chrono::steady_clock::now();
    return DataStatus::HasData;
  }
  NetworkStatus getNetworkStatus() const override { return {}; }
  bool isLocal() const override { return false; }
#ifndef MAGICSTAR_LEGACY_NETHER_ID
  bool isLan() const override { return false; }
#endif
  bool isEncrypted() const override {
    return true;
  } // Accepted after authenticated DTLS.
  void update() override {}
  void flush(std::function<void()> &&callback) override {
    if (!writes.schedule(std::move(callback)))
      close();
  }
  bool check(std::string_view frame, bool routed) {
    using namespace packet_adapters;
    auto current = stage.load();
    if (current == Stage::Settings) {
      // Primary RequestNetworkSettings (193), protocol 2259, no subclients.
      if (frame != std::string_view("\xc1\x01\x00\x00\x08\xd3", 6))
        return false;
      return stage.compare_exchange_strong(current, Stage::Login);
    }
    if (current == Stage::Accepted)
      return InspectLoginPrefix(frame, 2259).status ==
             LoginFrameStatus::Unrelated;
    if (!routed || current != Stage::Login || !frame.starts_with('\x01'))
      return false;
    auto prefix = InspectLoginPrefix(frame, 2259);
    if (prefix.status != LoginFrameStatus::Ready)
      return false;
    size_t offset = prefix.protocol_offset + 4;
    auto size = wire::readVarUInt<uint32_t>(frame, offset);
    if (!size || api.login(generation, frame.data() + offset,
                           static_cast<int>(*size)) != 1)
      return false;
    logger->info("MagicStar NN{} login bound", backend::kHostTarget);
    return stage.compare_exchange_strong(current, Stage::Accepted);
  }
};

std::mutex bindings;
std::unordered_map<BatchedNetworkPeer *, std::weak_ptr<Channel>> channels;

void notifyLost(auto &net, NetworkIdentifier const &id) {
#ifdef MAGICSTAR_HOST_819
  constexpr auto reason = ::Connection::DisconnectFailReason::ConnectionLostDeprecated;
#else
  constexpr auto reason = ::Connection::DisconnectFailReason::ConnectionLost;
#endif
  if constexpr (requires { net.onConnectionClosed(id, reason, {}, {}, true, Json::Value{}); })
    net.onConnectionClosed(id, reason, {}, {}, true, Json::Value{});
  else if constexpr (requires { net.onConnectionClosed(id, reason, {}, true, Json::Value{}); })
    net.onConnectionClosed(id, reason, {}, true, Json::Value{});
  else
    net.onConnectionClosed(id, reason, {}, true);
}

// The 1.4.4 SDK exposes the connection list without an ID lookup method.
// Callers retain the recursive network lock while using the borrowed pointer.
NetworkConnection* connectionLocked(NetworkSystem& net, const NetworkIdentifier& id) {
#ifdef MAGICSTAR_HOST_819
  for (const auto& c : net.mConnections.get())
    if (c && c->mId.get() == id) return c.get();
  return nullptr;
#else
  return net.getConnectionFromId(id);
#endif
}

struct Slot {
  PeerId id;
  std::weak_ptr<Channel> leaf;
  std::weak_ptr<BatchedNetworkPeer> batch;
  uint64_t generation;
  BatchedNetworkPeer *key;
  bool notified{};
  Slot(const ::NetherNet::NetworkID &remote, std::shared_ptr<Channel> const &p,
       std::shared_ptr<BatchedNetworkPeer> const &b)
      : id(remote), leaf(p), batch(b), generation(p->generation), key(b.get()) {
  }
  enum class Route { Gone, Exact, Other };
  Route route(NetworkSystem &net) {
    std::scoped_lock lock(*net.mConnectionsMutex);
    auto c = connectionLocked(net, id);
    if (!c)
      return Route::Gone;
    auto target = leaf.lock();
    auto b = c->mBatchedPeer.lock();
    if (!target || !b || batch.owner_before(b) || b.owner_before(batch))
      return Route::Other;
    bool seen = false;
    std::shared_ptr<NetworkPeer> p = c->mPeer;
    for (int i = 0; p && i < 16; ++i, p = p->mPeer) {
      if (p == b)
        seen = true;
      if (seen && p == target)
        return Route::Exact;
    }
    return Route::Other;
  }
  bool drain(NetworkSystem &net) {
    auto p = leaf.lock();
    auto current = route(net);
    if (current == Route::Exact && !notified && active) {
      const auto sent = api.sent(generation);
      if (sent >= 0) {
        p->writes.pump(sent,
                       [&] { return active && route(net) == Route::Exact; });
        return false;
      }
    }
    if (current == Route::Exact && !notified) {
      notified = true;
      notifyLost(net, id);
      return false;
    }
    if (current == Route::Exact)
      return false;
    if (p)
      p->close();
    {
      std::scoped_lock lock(bindings);
      auto it = channels.find(key);
      if (it != channels.end() && !it->second.owner_before(leaf) &&
          !leaf.owner_before(it->second))
        channels.erase(it);
      registered.store(channels.size());
    }
    logger->info("MagicStar NN{} retired", backend::kHostTarget);
    return true;
  }
};
std::list<Slot> slots;
void poll(NetworkSystem &net) {
  slots.remove_if([&](Slot &s) { return s.drain(net); });
  if (!active || !net.mRemoteConnector || slots.size() >= 100)
    return;
  // An idle listener needs at most one cgo poll per game tick. Never
  // throttle established connections or a backlog of already accepted peers.
  using Clock = std::chrono::steady_clock;
  static Clock::time_point nextClaim{};
  const auto now = Clock::now();
  if (now < nextClaim)
    return;
  uint64_t value{};
  auto generation = api.claim(&value);
  if (!generation) {
    nextClaim = now + std::chrono::milliseconds(50);
    return;
  }
  auto temp = net.mRemoteConnector->getNetworkIdentifier();
  auto &peer = temp.mNetherNetId.emplace<NetherNet::P2P::NetworkID>();
  static_assert(sizeof(peer.mUnk9df456) == sizeof(value));
  std::memcpy(&peer.mUnk9df456, &value, sizeof(value));
  PeerId id{temp.mNetherNetId};
  {
    std::scoped_lock lock(*net.mConnectionsMutex);
    if (id.mType != NetworkIdentifier::Type::NetherNet || id.isUnassigned() ||
        id.getNetherNetOrRakNetIDAsString() != std::to_string(value) || connectionLocked(net, id)) {
      api.drop(generation);
      return;
    }
  }
  auto p = std::make_shared<Channel>(generation, value);
  if (!net.onNewIncomingConnection(id, std::shared_ptr<NetworkPeer>(p))) {
    p->close();
    return;
  }
  std::scoped_lock lock(*net.mConnectionsMutex);
  auto c = connectionLocked(net, id);
  auto b = c ? c->mBatchedPeer.lock() : nullptr;
  auto &slot = slots.emplace_back(id.mNetherNetId, p, b);
  if (!b || slot.route(net) != Slot::Route::Exact) {
    p->close();
    return;
  }
  {
    std::scoped_lock guard(bindings);
    channels[b.get()] = p;
    registered.store(channels.size());
  }
  p->stage = Channel::Stage::Settings;
  logger->info("MagicStar NN{} attached", backend::kHostTarget);
}
LL_TYPE_INSTANCE_HOOK(Events, ll::memory::HookPriority::Normal, NetworkSystem,
                      &NetworkSystem::runEvents, void, bool critical) {
  origin(critical);
  if ((!active && !registered.load()) || pumping.test_and_set())
    return;
  try {
    poll(*this);
  } catch (...) {
    if (active.exchange(false))
      api.stop();
    logger->error("MagicStar NN{} event failure", backend::kHostTarget);
  }
  pumping.clear();
}
} // namespace

bool ownsLoopback(NetworkIdentifier const &source) {
  if (!active || source.mType != NetworkIdentifier::Type::NetherNet)
    return false;
  const auto id = source.getNetherNetOrRakNetIDAsString();
  std::scoped_lock lock(bindings);
  for (const auto &[_, weak] : channels) {
    auto p = weak.lock();
    if (p && p->stage == Channel::Stage::Login &&
        std::to_string(p->remote) == id)
      return true;
  }
  return false;
}

bool admit(BatchedNetworkPeer *peer, std::string_view frame, bool routed) {
  if (!registered.load())
    return true;
  std::shared_ptr<Channel> p;
  {
    std::scoped_lock lock(bindings);
    auto it = channels.find(peer);
    if (it == channels.end())
      return true;
    p = it->second.lock();
    if (!p)
      return false;
  }
  if (p->check(frame, routed))
    return true;
  logger->warn("MagicStar NN{} rejected stage={}", backend::kHostTarget, int(p->stage.load()));
  p->close();
  return false;
}

void start(ll::mod::NativeMod &mod, native::RuntimeConfig const &options) {
  logger = &mod.getLogger();
  HMODULE module = companion(mod.getModDir());
  if (!module) {
    logger->warn("MagicStar NN{} companion unavailable", backend::kHostTarget);
    return;
  }
  auto resolve = [&](auto &fn, const char *name) {
    fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(
        GetProcAddress(module, name));
    return fn != nullptr;
  };
#ifdef MAGICSTAR_EXTERNAL_NETHERNET
  constexpr auto startName = "MSNNStartV2";
#else
  constexpr auto startName = "MSNNStartV1";
#endif
  if (!resolve(api.start, startName) || !resolve(api.stop, "MSNNStop") ||
      !resolve(api.claim, "MSNNClaim") || !resolve(api.status, "MSNNStatus") ||
      !resolve(api.drop, "MSNNDrop") || !resolve(api.read, "MSNNRead") ||
      !resolve(api.write, "MSNNWrite") || !resolve(api.sent, "MSNNSent") ||
      !resolve(api.login, "MSNNLogin")) {
    logger->warn("MagicStar NN{} interface unavailable", backend::kHostTarget);
    return;
  }
  static const auto hookError = Events::hook();
  if (hookError) {
    logger->warn("MagicStar NN{} event hook unavailable", backend::kHostTarget);
    return;
  }
  uint16_t dataPort{};
#ifdef MAGICSTAR_EXTERNAL_NETHERNET
  const auto &address = options.netherNetPublicIP;
  int bound = api.start(options.netherNetJoinPort, options.netherNetDataPort,
                        address.data(), static_cast<int>(address.size()), &dataPort);
#else
  int bound = api.start(options.netherNetJoinPort);
#endif
  if (bound <= 0) {
    logger->warn("MagicStar NN{} unavailable stage={}", backend::kHostTarget, bound);
    return;
  }
  onTick = listen<TickEvent>(qualifiedTick,
      [ticks = 0u](TickEvent &event) mutable {
        if (!active || ticks++ % 20)
          return;
        auto handler = ll::service::getServerNetworkHandler();
        if (handler)
          api.status(static_cast<int>(event.level().getActivePlayerCount()),
                     handler->mMaxNumPlayers);
      });
  onStop = listen<ll::event::ServerStoppingEvent>("ll::event::server::ServerStoppingEvent",
      [](ll::event::ServerStoppingEvent &) {
        if (active.exchange(false))
          api.stop();
      });
  if (!onTick || !onStop) {
    logger->warn("MagicStar NN{} event registration failed tick={} stop={}",
                 backend::kHostTarget, bool(onTick), bool(onStop));
    api.stop();
    stop();
    return;
  }
  active = true;
  if (dataPort)
    logger->info("MagicStar NN{} network TCP={} WebRTC UDP={}", backend::kHostTarget, bound, dataPort);
  else
    logger->info("MagicStar NN{} loopback TCP={}", backend::kHostTarget, bound);
}
void stop() {
  if (active.exchange(false))
    api.stop();
  auto &bus = ll::event::EventBus::getInstance();
  if (onTick)
    bus.removeListener(onTick);
  if (onStop)
    bus.removeListener(onStop);
  onTick.reset();
  onStop.reset();
}
} // namespace magicstar::host::nether
