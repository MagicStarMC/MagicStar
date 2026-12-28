#include "Connection.h"

#include "MagicStar/BackendProfile.h"
#include "MagicStar/Native/LegacyLoginProof.h"
#include "MagicStar/Native/P121WindowsLogin.h"
#include "MagicStar/Translation/Session.h"

#include "ll/api/memory/Hook.h"
#include "ll/api/service/Bedrock.h"
#include "mc/deps/core/utility/ReadOnlyBinaryStream.h"
#include "mc/network/BatchedNetworkPeer.h"
#include "mc/network/ConnectionRequest.h"
#include "mc/network/MinecraftPackets.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/NetworkSystem.h"
#include "mc/network/ServerNetworkHandler.h"
#include "mc/network/packet/LoginPacket.h"

#include <Windows.h>

namespace magicstar::host {
namespace {
using namespace native;
using Reader = Bedrock::Result<void> (Packet::*)(ReadOnlyBinaryStream&, cereal::ReflectionCtx const&);
std::uintptr_t readerAddress{};

std::shared_ptr<Connection> selectedConnection(NetworkIdentifier const& source) {
    auto network = ll::service::getNetworkSystem();
    if (!network) return {};
    std::shared_ptr<BatchedNetworkPeer> peer;
    {
        std::scoped_lock lock(*network->mConnectionsMutex);
        auto* connection = network->getConnectionFromId(source);
        if (connection) peer = connection->mBatchedPeer.lock();
    }
    if (!peer) return {};
    auto binding = findConnection(peer.get());
    if (!binding || !SameIngressPeer(peer, binding->peer.lock())) return {};
    return binding;
}

LL_TYPE_INSTANCE_HOOK(
    ReadLogin, ll::memory::HookPriority::Normal, Packet, readerAddress, Bedrock::Result<void>,
    ReadOnlyBinaryStream& stream, cereal::ReflectionCtx const& context
) {
    auto selected = pendingWindowsLogin.take(stream.mView, stream.mReadPointer);
    auto binding = selected.peer ? findConnection(selected.peer.get()) : nullptr;
    if (!binding || !SameIngressPeer(selected.peer, binding->peer.lock()) ||
        binding->session->route.client != selected.protocol || mSenderSubId != SubClientId::PrimaryClient)
        return origin(stream, context);

    LoginPlatformScope scope(selected.protocol);
    auto decoded = origin(stream, context);
    std::scoped_lock guard(binding->loginMutex);
    if (!decoded) binding->proof.reset();
    else if (binding->proof) binding->proof->decoded = this;
    return decoded;
}

LL_TYPE_INSTANCE_HOOK(
    DevicePlatform, ll::memory::HookPriority::Normal, BaseConnectionRequest,
    &BaseConnectionRequest::getDeviceOS, BuildPlatform
) {
    const auto platform = origin();
    return platform == BuildPlatform::UwpDeprecated && LoginPlatformScope::translatesUwp(this)
        ? BuildPlatform::Win32 : platform;
}

// The only consumer of a proof is the validation call made by BDS while
// handling that same decoded packet on the original live peer.
struct ActiveLogin {
    static inline thread_local ActiveLogin* current{};
    ActiveLogin* previous = current;
    std::shared_ptr<Connection> connection;
    std::shared_ptr<VerifiedLogin> proof;

    ActiveLogin(std::shared_ptr<Connection> binding, const LoginPacket& packet) : connection(std::move(binding)) {
        std::scoped_lock guard(connection->loginMutex);
        proof = std::move(connection->proof);
        if (proof && proof->decoded != &packet) proof.reset();
        current = this;
    }
    ~ActiveLogin() { current = previous; }
};

LL_TYPE_INSTANCE_HOOK(
    HandleLogin, ll::memory::HookPriority::High, ServerNetworkHandler, &ServerNetworkHandler::$handle,
    void, NetworkIdentifier const& source, std::shared_ptr<LoginPacket> packet
) {
    auto binding = selectedConnection(source);
    if (!binding || !packet || packet->mSenderSubId != SubClientId::PrimaryClient ||
        !SupportsLegacyLoginUwp(binding->session->route.client))
        return origin(source, std::move(packet));
    ActiveLogin active(binding, *packet);
    BaseConnectionRequest const* request = packet->mConnectionRequest.get();
    LoginPlatformScope scope(binding->session->route.client, request);
    origin(source, std::move(packet));
}

LL_TYPE_INSTANCE_HOOK(
    ValidateLogin, ll::memory::HookPriority::High, ServerNetworkHandler,
    &ServerNetworkHandler::$_validateLoginPacket, std::optional<PlayerAuthenticationInfo>,
    NetworkIdentifier const& source, LoginPacket const& packet
) {
    auto* active = ActiveLogin::current;
    if (active && active->proof && active->proof->decoded == &packet &&
        active->connection == selectedConnection(source)) {
        const auto proof = std::move(active->proof);
        return legacyAccount(proof->identity);
    }
    return origin(source, packet);
}
} // namespace

bool prepareLogin(Connection& connection, std::string& frame) {
    const auto protocol = connection.session->route.client;
    if (!SupportsLegacyLoginUwp(protocol)) return true;
    auto peer = connection.peer.lock();
    const auto prefix = packet_adapters::InspectLoginPrefix(frame, backend::kProtocol);
    if (!peer || prefix.status != packet_adapters::LoginFrameStatus::Ready) return false;
    auto proof = verifyLoginEnvelope(protocol, frame, prefix);
    if (proof.status == ProofStatus::Invalid) return false;
    {
        std::scoped_lock lock(connection.loginMutex);
        connection.proof = std::move(proof.verified);
    }
    pendingWindowsLogin.prepare(frame, prefix.protocol_offset, {protocol, 0, peer, {}});
    return true;
}

bool installLogin(ResidentHooks& hooks, const std::filesystem::path& directory) {
    const auto reader = hooks.ensure(NetworkHook::LoginPacketRead, [] {
        const auto slot = ll::memory::getVtableIndex(static_cast<Reader>(&Packet::_read));
        auto login = MinecraftPackets::createPacket(MinecraftPacketIds::Login);
        if (!slot || *slot != 16 || !login || login->getId() != MinecraftPacketIds::Login) return -1;
        auto table = *reinterpret_cast<void* const* const*>(login.get());
        readerAddress = reinterpret_cast<std::uintptr_t>(table[*slot]);
        return readerAddress ? ReadLogin::hook() : -1;
    });
    if (reader || hooks.ensure(NetworkHook::LoginDevicePlatform, [] { return DevicePlatform::hook(); }) ||
        hooks.ensure(NetworkHook::LegacyLogin, [] { return HandleLogin::hook(); })) return false;

    if (verifyLegacyLogin) return true;
    const auto path = std::filesystem::absolute(directory / "LegacyLogin.dll");
    if (!std::filesystem::is_regular_file(path)) return false;
    const auto module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto verify = module ? reinterpret_cast<VerifyLegacyLogin>(GetProcAddress(module, "VerifyLegacyLoginV1")) : nullptr;
    if (!verify || hooks.ensure(NetworkHook::LegacyOnlineValidation, [] { return ValidateLogin::hook(); })) return false;
    verifyLegacyLogin = verify;
    return true;
}

} // namespace magicstar::host
