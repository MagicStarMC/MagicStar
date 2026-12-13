#include "MagicStar/Native/HookManager.h"

#include "MagicStar/Native/BackendAbiValidator.h"
#include "MagicStar/Native/NetworkHookEntrypoints.h"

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

struct NetworkSingleSendHook : public NetworkSystem {
private:
    using NativeSend = decltype(&NetworkSystem::send);
    inline static ll::memory::FuncPtr target_{};
    inline static NativeSend original_send_{};

public:
    static int hook(bool suspendThreads = true) {
        if (!target_) { target_ = ll::memory::resolveIdentifier<NativeSend>(&NetworkSystem::send); }
        return ll::memory::hookEx(
            target_,
            ll::memory::toFuncPtr(&NetworkSingleSendHook::detour),
            reinterpret_cast<ll::memory::FuncPtr*>(&original_send_),
            ll::memory::HookPriority::Normal,
            ll::memory::RegisterSaveOptions::SaveNone,
            suspendThreads
        );
    }

    static void SendOriginal(
        NetworkSystem& network, NetworkIdentifier const& source, Packet const& packet, SubClientId recipientSubId
    ) {
        (network.*original_send_)(source, packet, recipientSubId);
    }

    void detour(NetworkIdentifier const& source, Packet const& packet, SubClientId recipientSubId) {
        sendP2193BusinessSingle(*this, source, packet, recipientSubId, &SendOriginal);
    }
};

LL_TYPE_INSTANCE_HOOK(
    P2193BusinessMultipleSendHook,
    ll::memory::HookPriority::Normal,
    NetworkSystem,
    &NetworkSystem::sendToMultiple,
    void,
    std::vector<NetworkIdentifierWithSubId> const& recipients,
    Packet const& packet
) {
    static_assert(std::is_same_v<decltype(_OriginalFunc), MultipleSendOrigin>);
    sendP2193BusinessToMultiple(*this, recipients, packet, _OriginalFunc, &NetworkSingleSendHook::SendOriginal);
}

LL_TYPE_INSTANCE_HOOK(
    P2193BusinessBroadcastHook,
    ll::memory::HookPriority::Normal,
    LoopbackPacketSender,
    &LoopbackPacketSender::$sendToClients,
    void,
    std::vector<NetworkIdentifierWithSubId> const& recipients,
    Packet const& packet
) {
    static_assert(std::is_same_v<decltype(_OriginalFunc), BroadcastOrigin>);
    broadcastP2193Business(*this, recipients, packet, _OriginalFunc, &NetworkSingleSendHook::SendOriginal);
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

    const bool reuseSingleSend = mHooks.installed(NetworkHook::SingleSend);
    const int sendResult = mHooks.ensure(NetworkHook::SingleSend, [] { return NetworkSingleSendHook::hook(); });
    if (sendResult != 0) {
        logger.error("MagicStar p2193_backend_business stage=single_send_hook_failed status={}", sendResult);
        return false;
    }
    logger.info("MagicStar p2193_backend_business stage=single_send_hook_{}",
                reuseSingleSend ? "reused" : "installed");
    const int multipleResult = mHooks.ensure(NetworkHook::P2193BusinessMultipleSend, [] {
        return P2193BusinessMultipleSendHook::hook();
    });
    if (multipleResult != 0) {
        logger.error("MagicStar p2193_backend_business stage=multiple_send_hook_failed status={}", multipleResult);
        return false;
    }
    const int broadcastResult = mHooks.ensure(NetworkHook::P2193BusinessBroadcast, [] {
        return P2193BusinessBroadcastHook::hook();
    });
    if (broadcastResult != 0) {
        logger.error("MagicStar p2193_backend_business stage=broadcast_hook_failed status={}", broadcastResult);
        return false;
    }

    logger.info("MagicStar F001 hooks {}: request-settings, connection-close, ingress-receive",
                reuseBaseHooks ? "reused" : "installed");
    return true;
}

} // namespace magicstar::native
