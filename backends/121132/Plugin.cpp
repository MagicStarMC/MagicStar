#include "MagicStar/Native/P1219xLoginShape.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/mod/RegisterHelper.h"
#include "ll/api/service/Bedrock.h"
#include "mc/certificates/identity/PlayerAuthenticationInfo.h"
#include "mc/network/BatchedNetworkPeer.h"
#include "mc/network/CompressedNetworkPeer.h"
#include "mc/network/ConnectionRequest.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/NetworkIdentifier.h"
#include "mc/network/NetworkSystem.h"
#include "mc/network/ServerConnectionAuthValidator.h"
#include "mc/network/ServerNetworkHandler.h"
#include "mc/network/packet/DisconnectPacket.h"
#include "mc/network/packet/PacketViolationWarningPacket.h"
#include "mc/network/packet/RequestNetworkSettingsPacket.h"
#include "mc/network/MinecraftPackets.h"
#include "mc/network/packet/PlayerAuthInputPacket.h"
#include "mc/network/packet/ServerboundLoadingScreenPacket.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/Tick.h"
#include <array>
#include <atomic>
#include <filesystem>
#include <mutex>
#include <unordered_map>
#include <windows.h>

namespace
{
using namespace magicstar;
using Peer = BatchedNetworkPeer;
using Key = unsigned long long;
using Status = NetworkPeer::DataStatus;
enum class Direction
{
    Incoming,
    Outgoing
};

Key (*openRoute)(int);
void (*closeRoute)(Key);
int (*translate)(Key, int, int, const void *, int, void *, int);

int (*inputSample)(int, void *, int);

bool loadCodec()
{
    HMODULE plugin{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&openRoute), &plugin))
        return false;
    std::array<wchar_t, 32768> path{};
    auto size = GetModuleFileNameW(plugin, path.data(), path.size());
    if (!size || size >= path.size())
        return false;
    auto file = std::filesystem::path(path.data()).parent_path() / L"MagicStarCodec.dll";
    // Go runtimes are process-lifetime modules. Keep the reference through plugin shutdown.
    auto dll = LoadLibraryExW(file.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dll)
        return false;
    openRoute = reinterpret_cast<decltype(openRoute)>(GetProcAddress(dll, "MSNewRoute"));
    closeRoute = reinterpret_cast<decltype(closeRoute)>(GetProcAddress(dll, "MSDropRoute"));
    translate = reinterpret_cast<decltype(translate)>(GetProcAddress(dll, "MSConvert"));
    inputSample = reinterpret_cast<decltype(inputSample)>(GetProcAddress(dll, "MSInputSample"));
    return openRoute && closeRoute && translate && inputSample;
}

auto &logger()
{
    return ll::mod::NativeMod::current()->getLogger();
}

std::shared_ptr<ServerboundLoadingScreenPacket> loadingEnd()
{
    auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::ServerboundLoadingScreenPacket);
    if (!packet || packet->getId() != MinecraftPacketIds::ServerboundLoadingScreenPacket)
        return {};
    auto end = std::static_pointer_cast<ServerboundLoadingScreenPacket>(packet);
    end->mServerboundLoadingScreenPacketType = ServerboundLoadingScreenPacketType::EndLoadingScreen;
    end->mLoadingScreenId.get().mValue.reset();
    return end;
}

std::string loadingEndFrame;

bool checkLoadingEnd()
{
    auto end = loadingEnd();
    auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::ServerboundLoadingScreenPacket);
    if (!end || !decoded)
        return false;
    BinaryStream bytes;
    end->write(bytes);
    ReadOnlyBinaryStream reader(bytes.mBuffer, false);
    if (!decoded->_read(reader) || reader.mHasOverflowed || reader.mReadPointer != bytes.mBuffer.size() ||
        !decoded->isValid())
        return false;
    auto &payload = static_cast<ServerboundLoadingScreenPacket &>(*decoded);
    if (payload.mServerboundLoadingScreenPacketType != ServerboundLoadingScreenPacketType::EndLoadingScreen ||
        payload.mLoadingScreenId.get().mValue.has_value())
        return false;
    BinaryStream header;
    header.writeUnsignedVarInt(static_cast<unsigned>(end->getId()), "packetId", "");
    loadingEndFrame = header.mBuffer + bytes.mBuffer;
    return true;
}

bool checkInput()
{
    bool passed = true;
    for (int index = 0; index < 6; ++index)
    {
        std::array<char, 4096> bytes{};
        int size = inputSample(index, bytes.data(), static_cast<int>(bytes.size()));
        auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::PlayerAuthInputPacket);
        if (!packet || size <= 0 || size > bytes.size())
            return false;
        std::string_view body(bytes.data(), size);
        ReadOnlyBinaryStream stream(body, false);
        bool read = static_cast<bool>(packet->_read(stream));
        auto &input = static_cast<PlayerAuthInputPacket &>(*packet);
        int model = static_cast<int>(input.mNewInteractionModel);
        bool valid = read && packet->isValid();
        BinaryStream encoded;
        if (valid)
            packet->write(encoded);
        bool matches = valid && !stream.mHasOverflowed && stream.mReadPointer == body.size() &&
                       model == (index < 3 ? index : 1) && input.mClientTick.get().mValue == 987 &&
                       encoded.mBuffer == body;
        logger().info("Lab898 stage=sample_{}_read_{}_valid_{}_model_{}_bytes_{}_of_{}_match_{}", index,
                      int(read), int(valid), model, stream.mReadPointer, size, int(matches));
        passed &= matches;
    }
    return passed;
}

struct Route
{
    std::weak_ptr<Peer> peer;
    int version;
    Key key;
    std::atomic<bool> worldSent{false};
    std::atomic<bool> spawned{false};
    std::atomic<bool> initializationSeen{false};
    std::atomic<bool> loadingEndPending{false};
    std::mutex mutex;
    std::unordered_map<unsigned, unsigned> counts;

    Route(std::shared_ptr<Peer> const &owner, int protocol) : peer(owner), version(protocol), key(openRoute(protocol))
    {
    }
    ~Route()
    {
        if (key)
            closeRoute(key);
    }

    bool convert(Direction direction, unsigned id, std::string_view frame, size_t header, std::string &result)
    {
        if (frame.size() > 8U << 20)
            return false;
        const auto body = frame.substr(header);
        std::lock_guard guard(mutex);
        thread_local std::vector<char> output(8U << 20);
        const int n = translate(key, static_cast<int>(direction), id, body.data(), static_cast<int>(body.size()),
                                output.data(), static_cast<int>(output.size()));
        const auto code = n < 0 ? -n : 0;
        const auto count = ++counts[(static_cast<unsigned>(direction) << 16) | (code << 10) | id];
        if (count == 1 || (id == 144 && count % 200 == 0) || (id == 174 && count % 32 == 0))
            logger().info("Lab898 stage={}_{}_code_{}_count_{}_route_{}",
                          direction == Direction::Incoming ? "in" : "out", id, code, count, key);
        if (n < 0 || static_cast<size_t>(n) > output.size())
            return false;
        result.assign(frame.substr(0, header));
        result.append(output.data(), n);
        return true;
    }
};

std::mutex routesMutex;
std::unordered_map<Peer *, std::shared_ptr<Route>> routes;

std::shared_ptr<Route> lookup(Peer *peer)
{
    std::lock_guard guard(routesMutex);
    auto it = routes.find(peer);
    if (it == routes.end())
        return {};
    if (it->second->peer.lock().get() == peer)
        return it->second;
    routes.erase(it);
    return {};
}

LL_TYPE_INSTANCE_HOOK(Settings, ll::memory::HookPriority::High, ServerNetworkHandler, &ServerNetworkHandler::$handle,
                      void, NetworkIdentifier const &source, RequestNetworkSettingsPacket const &request)
{
    const auto address = source.getIPAndPort();
    if (!address.starts_with("127.0.0.1:") || address == "127.0.0.1:65535")
        return;
    const int version = request.mClientNetworkVersion;
    if (!P120ReadinessBit(version))
        return origin(source, request);
    auto network = ll::service::getNetworkSystem();
    auto conn = network ? network->getConnectionFromId(source) : nullptr;
    if (!conn)
        return;
    auto peer = conn->mBatchedPeer.lock();
    auto compression = conn->mCompressedPeer.lock();
    if (!peer || !compression || compression->mCompressionEnabled)
        return;
    auto route = std::make_shared<Route>(peer, version);
    if (!route->key)
        return;
    {
        std::lock_guard guard(routesMutex);
        std::erase_if(routes, [](auto const &row) { return row.second->peer.expired(); });
        if (!routes.emplace(peer.get(), route).second)
            return;
    }
    compression->mHybridCompressionEnabled = version >= 649;
    auto &field = const_cast<RequestNetworkSettingsPacket &>(request).mClientNetworkVersion;
    struct Restore
    {
        int &field;
        int version;
        ~Restore()
        {
            field = version;
        }
    } restore{field, version};
    field = 898;
    logger().info("Lab898 stage=settings_{}_route_{}", version, route->key);
    origin(source, request);
}

LL_TYPE_INSTANCE_HOOK(Receive, ll::memory::HookPriority::Normal, BatchedNetworkPeer,
                      &BatchedNetworkPeer::$_receivePacket, NetworkPeer::DataStatus, std::string &frame,
                      std::shared_ptr<std::chrono::steady_clock::time_point> const &stamp)
{
    auto route = lookup(this);
    // Let BDS dispatch EndLoadingScreen normally, after #113 and before the next client frame.
    if (route && route->loadingEndPending.exchange(false))
    {
        frame = loadingEndFrame;
        if (stamp)
            *stamp = std::chrono::steady_clock::now();
        logger().info("Lab898 stage=loading_end_route_{}", route->key);
        return Status::HasData;
    }
    const auto status = origin(frame, stamp);
    if (status != Status::HasData)
        return status;
    if (!route)
        return status;
    packet_adapters::detail::PacketCursor cursor(frame);
    const auto id = cursor.var32();
    if (!cursor.valid() || id >= 1024)
        return Status::BrokenData;
    if (id == 1)
    {
        try
        {
            auto prefix = packet_adapters::InspectLoginPrefix(frame, route->version);
            if (prefix.status != packet_adapters::LoginFrameStatus::Ready ||
                !native::login_shape::wrapLegacyChain(frame, prefix))
                return Status::BrokenData;
            frame.replace(prefix.protocol_offset, 4, "\x00\x00\x03\x82", 4);
            return status;
        }
        catch (...)
        {
            return Status::BrokenData;
        }
    }
    if (id == 4)
        return status;
    if (id == 23)
    {
        // Legacy TickSync has no inbound packet in 898. Reply on the same encrypted peer.
        if (!route->worldSent || frame.size() != 17 || frame.substr(9) != std::string(8, 0))
            return Status::NoData;
        if (auto level = ll::service::getLevel())
        {
            auto tick = level->getCurrentTick().tickID;
            std::string reply(frame, 0, 9);
            reply.append(reinterpret_cast<const char *>(&tick), sizeof(tick));
            this->sendPacket(reply, NetworkPeer::Reliability::ReliableOrdered, Compressibility::Compressible);
        }
        return Status::NoData;
    }
    std::string converted;
    if (!route->convert(Direction::Incoming, id, frame, cursor.offset(), converted))
        return Status::NoData;
    frame.swap(converted);
    // The codec rejects receipts that do not match this connection's StartGame runtime ID.
    if (id == 113 && route->spawned && !route->initializationSeen.exchange(true))
        route->loadingEndPending = true;
    return status;
}

LL_TYPE_INSTANCE_HOOK(Send, ll::memory::HookPriority::Normal, BatchedNetworkPeer, &BatchedNetworkPeer::$sendPacket,
                      void, std::string const &frame, NetworkPeer::Reliability reliability, Compressibility compression)
{
    auto route = lookup(this);
    if (!route)
        return origin(frame, reliability, compression);
    packet_adapters::detail::PacketCursor cursor(frame);
    const auto id = cursor.var32();
    if (!cursor.valid() || id >= 1024)
        return;
    if (id == 2 && route->worldSent && frame.size() == 5 && frame.substr(1) == std::string_view("\0\0\0\3", 4))
        route->spawned = true;
    if (id == 143 || id == 2 || id == 3 || (id == 23 && frame.size() == 17 && route->worldSent))
        return origin(frame, reliability, compression);
    std::string converted;
    if (route->convert(Direction::Outgoing, id, frame, cursor.offset(), converted))
    {
        if (id == 11)
            route->worldSent = true;
        origin(converted, reliability, compression);
    }
}

LL_TYPE_INSTANCE_HOOK(ObserveClose, ll::memory::HookPriority::Normal, NetworkSystem, &NetworkSystem::send, void,
                      NetworkIdentifier const &source, Packet const &packet, SubClientId sub)
{
    if (static_cast<int>(packet.getId()) == 156)
        logger().info("Lab898 stage=violation_{}",
                      static_cast<int>(static_cast<PacketViolationWarningPacket const &>(packet).mViolatingPacketId));
    if (static_cast<int>(packet.getId()) == 5)
        logger().info("Lab898 stage=disconnect_{}",
                      static_cast<int>(static_cast<DisconnectPacket const &>(packet).mReason));
    origin(source, packet, sub);
}

using Decision = std::variant<PlayerAuthenticationInfo, Connection::DisconnectFailReason>;
LL_TYPE_INSTANCE_HOOK(Auth, ll::memory::HookPriority::Normal, ServerConnectionAuthValidator,
                      &ServerConnectionAuthValidator::validate, Decision, ConnectionRequest const &request)
{
    auto decision = origin(request);
    if (auto reason = std::get_if<Connection::DisconnectFailReason>(&decision))
        logger().info("Lab898 stage=auth_rejected_{}", static_cast<int>(*reason));
    else if (std::holds_alternative<PlayerAuthenticationInfo>(decision))
        logger().info("Lab898 stage=auth_accepted");
    return decision;
}

class Lab
{
    std::vector<std::function<void()>> undo;
    template <class Hook> bool install()
    {
        if (Hook::hook())
            return false;
        undo.emplace_back([] { Hook::unhook(); });
        return true;
    }

  public:
    bool load()
    {
        return true;
    }
    bool enable()
    {
        auto value = std::getenv("MAGICSTAR_622_898_LAB");
        if (!value || std::string_view(value) != "isolated" || !loadCodec())
            return false;
        if (!checkInput())
        {
            logger().error("Lab898 stage=native_input_failed");
            return false;
        }
        if (!checkLoadingEnd())
        {
            logger().error("Lab898 stage=native_loading_failed");
            return false;
        }
        logger().info("Lab898 stage=native_loading_verified");
        if (!install<Auth>() || !install<ObserveClose>() || !install<Send>() ||
            !install<Receive>() || !install<Settings>())
        {
            disable();
            return false;
        }
        logger().info("Lab898 stage=enabled_rewrite");
        return true;
    }
    bool disable()
    {
        while (!undo.empty())
        {
            undo.back()();
            undo.pop_back();
        }
        std::lock_guard guard(routesMutex);
        routes.clear();
        return true;
    }
};
Lab lab;
} // namespace
LL_REGISTER_MOD(Lab, lab);
