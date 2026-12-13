#include "MagicStar/Native/HookManager.h"

#include "MagicStar/Native/BackendAbiValidator.h"
#include "MagicStar/Native/NetworkHookEntrypoints.h"

#    include "MagicStar/Native/P1001BackendTransport.h"
#include "ll/api/io/Logger.h"
#include "ll/api/memory/Hook.h"
#include "mc/network/LoopbackPacketSender.h"
#include "mc/network/ServerNetworkHandler.h"

#include <type_traits>
#include <utility>
#include <vector>

namespace magicstar::native {
namespace {

using NativeReceive = NetworkPeer::DataStatus (BatchedNetworkPeer::*)(
    std::string&, std::shared_ptr<std::chrono::steady_clock::time_point> const&);
using NativeClose = void (NetworkSystem::*)(NetworkIdentifier const&, Connection::DisconnectFailReason,
    std::string const&, std::string const&, bool, Json::Value const&);
static_assert(std::is_same_v<IngressReceiveOrigin, NativeReceive>);
static_assert(std::is_same_v<ConnectionCloseOrigin, NativeClose>);

// Validate the SDK declarations without installing the 2225 translation detours.
using NativeSend = void (NetworkSystem::*)(NetworkIdentifier const&, Packet const&, SubClientId);
using NativeBroadcast = void (LoopbackPacketSender::*)(std::vector<NetworkIdentifierWithSubId> const&, Packet const&);
using NativeLogin = void (ServerNetworkHandler::*)(NetworkIdentifier const&, std::shared_ptr<LoginPacket>);
static_assert(std::is_same_v<decltype(&NetworkSystem::send), NativeSend>);
static_assert(std::is_same_v<decltype(&LoopbackPacketSender::$sendToClients), NativeBroadcast>);
static_assert(requires { static_cast<NativeLogin>(&ServerNetworkHandler::$handle); });

} // namespace

static std::uintptr_t requestDispatcherTarget = 0;

LL_TYPE_INSTANCE_HOOK(
    IngressReceiveHook,
    ll::memory::HookPriority::Normal,
    BatchedNetworkPeer,
    &BatchedNetworkPeer::$_receivePacket,
    NetworkPeer::DataStatus,
    std::string& outData,
    std::shared_ptr<std::chrono::steady_clock::time_point> const& timepointPtr
) {
    static_assert(std::is_same_v<decltype(_OriginalFunc), IngressReceiveOrigin>);
    return receiveIngress(*this, outData, timepointPtr, _OriginalFunc);
}

LL_STATIC_HOOK(
    RequestNetworkSettingsHook,
    ll::memory::HookPriority::High,
    requestDispatcherTarget,
    void,
    IPacketHandlerDispatcher const* dispatcher,
    NetworkIdentifier const& source,
    NetEventCallback& callback,
    std::shared_ptr<Packet>& packet
) {
    static_assert(std::is_same_v<decltype(_OriginalFunc), RequestSettingsOrigin>);
    handleRequestSettings(dispatcher, source, callback, packet, _OriginalFunc);
}

LL_TYPE_INSTANCE_HOOK(
    ConnectionClosedHook,
    ll::memory::HookPriority::High,
    NetworkSystem,
    &NetworkSystem::$onConnectionClosed,
    void,
    NetworkIdentifier const&                    source,
    Connection::DisconnectFailReason const     reason,
    std::string const&                          messageFromServer,
    std::string const&                          messageBodyOverride,
    bool                                        skipDisconnectMessage,
    Json::Value const&                          sessionSummary
) {
    static_assert(std::is_same_v<decltype(_OriginalFunc), ConnectionCloseOrigin>);
    closeConnection(*this, source, reason, messageFromServer, messageBodyOverride,
                    skipDisconnectMessage, sessionSummary, _OriginalFunc);
}

// Resolve the SDK import thunk to the concrete native single-send target.
struct P1001SingleSendHook : public NetworkSystem {
private:
    inline static ll::memory::FuncPtr target_{};
    inline static NativeSend original_{};

public:
    static int hook() {
        if (!target_) target_ = ll::memory::resolveIdentifier<NativeSend>(&NetworkSystem::send);
        if (!target_) return -1;
        return ll::memory::hookEx(target_, ll::memory::toFuncPtr(&P1001SingleSendHook::detour),
                                 reinterpret_cast<ll::memory::FuncPtr*>(&original_),
                                 ll::memory::HookPriority::Normal,
                                 ll::memory::RegisterSaveOptions::SaveNone, true);
    }

    static void SendOriginal(NetworkSystem& network, const NetworkIdentifier& recipient,
                             const Packet& packet, SubClientId sub_id) {
        (network.*original_)(recipient, packet, sub_id);
    }

    void detour(const NetworkIdentifier& recipient, const Packet& packet, SubClientId sub_id) {
        sendP1001BackendSingle(*this, recipient, packet, sub_id, &SendOriginal);
    }
};

LL_TYPE_INSTANCE_HOOK(
    P1001MultipleSendHook, ll::memory::HookPriority::Normal, NetworkSystem,
    &NetworkSystem::sendToMultiple, void,
    const std::vector<NetworkIdentifierWithSubId>& recipients, const Packet& packet
) {
    static_assert(std::is_same_v<decltype(_OriginalFunc), P1001MultipleSendOrigin>);
    sendP1001BackendMultiple(*this, recipients, packet, _OriginalFunc, &P1001SingleSendHook::SendOriginal);
}

LL_TYPE_INSTANCE_HOOK(
    P1001BroadcastHook, ll::memory::HookPriority::Normal, LoopbackPacketSender,
    &LoopbackPacketSender::$sendToClients, void,
    const std::vector<NetworkIdentifierWithSubId>& recipients, const Packet& packet
) {
    static_assert(std::is_same_v<decltype(_OriginalFunc), P1001BroadcastOrigin>);
    broadcastP1001Backend(*this, recipients, packet, _OriginalFunc, &P1001SingleSendHook::SendOriginal);
}

bool HookManager::installP1001Transport(ll::io::Logger& logger) {
    if (mHooks.ensure(NetworkHook::SingleSend, [] { return P1001SingleSendHook::hook(); }) != 0 ||
        mHooks.ensure(NetworkHook::MultipleSend, [] { return P1001MultipleSendHook::hook(); }) != 0 ||
        mHooks.ensure(NetworkHook::Broadcast, [] { return P1001BroadcastHook::hook(); }) != 0) {
        logger.error("MagicStar p1001_backend stage=send_hook_failed");
        return false;
    }
    return true;
}

bool HookManager::installCore(ll::io::Logger& logger) {
    const bool reuseBaseHooks = mHooks.installed(NetworkHook::IngressReceive);
    if (!mHooks.installed(NetworkHook::RequestSettings)) {
        requestDispatcherTarget = resolveRequestSettingsDispatcher(logger);
        if (!requestDispatcherTarget) return false;
    }

    const int requestResult = mHooks.ensure(NetworkHook::RequestSettings, [] { return RequestNetworkSettingsHook::hook(); });
    if (requestResult != 0) {
        logger.error("MagicStar disabled: RequestNetworkSettings hook failed ({})", requestResult);
        return false;
    }
    const int closeResult = mHooks.ensure(NetworkHook::ConnectionClose, [] { return ConnectionClosedHook::hook(); });
    if (closeResult != 0) {
        logger.error("MagicStar disabled: connection-close hook failed ({})", closeResult);
        return false;
    }
    const int receiveResult = mHooks.ensure(NetworkHook::IngressReceive, [] { return IngressReceiveHook::hook(); });
    if (receiveResult != 0) {
        logger.error("MagicStar disabled: ingress receive hook failed ({})", receiveResult);
        return false;
    }

    logger.info("MagicStar F001 hooks {}: request-settings, connection-close, ingress-receive",
                reuseBaseHooks ? "reused" : "installed");
    return true;
}

} // namespace magicstar::native
