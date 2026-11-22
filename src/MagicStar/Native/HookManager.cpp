#include "MagicStar/Native/HookManager.h"

#include "MagicStar/Native/BackendAbiValidator.h"
#include "MagicStar/Native/NetworkHookEntrypoints.h"

#include "ll/api/io/Logger.h"
#include "ll/api/memory/Hook.h"

#include <type_traits>
#include <utility>

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "mc/network/packet/LoginPacketPayload.h"
#    include <cstddef>
#endif

namespace magicstar::native {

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

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
static_assert(sizeof(LoginPacketPayload) == 16);
static_assert(offsetof(LoginPacketPayload, mClientNetworkVersion) == 0);

struct LatestStartGameSendHook : public NetworkSystem {
private:
    using NativeSend = decltype(&NetworkSystem::send);
    inline static ll::memory::FuncPtr target_{};
    inline static NativeSend original_send_{};

public:
    static int hook(bool suspendThreads = true) {
        if (!target_) { target_ = ll::memory::resolveIdentifier<NativeSend>(&NetworkSystem::send); }
        return ll::memory::hookEx(
            target_,
            ll::memory::toFuncPtr(&LatestStartGameSendHook::detour),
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
        sendSingle(*this, source, packet, recipientSubId, &SendOriginal);
    }
};

LL_TYPE_INSTANCE_HOOK(
    LatestRosterBroadcastHook,
    ll::memory::HookPriority::Normal,
    LoopbackPacketSender,
    &LoopbackPacketSender::$sendToClients,
    void,
    std::vector<NetworkIdentifierWithSubId> const& recipients,
    Packet const& packet
) {
    static_assert(std::is_same_v<decltype(_OriginalFunc), BroadcastOrigin>);
    ::magicstar::native::sendBroadcast(*this, recipients, packet, _OriginalFunc, &LatestStartGameSendHook::SendOriginal);
}

LL_TYPE_INSTANCE_HOOK(
    LatestLoginHook,
    ll::memory::HookPriority::High,
    ServerNetworkHandler,
    &ServerNetworkHandler::$handle,
    void,
    NetworkIdentifier const& source,
    std::shared_ptr<LoginPacket> packet
) {
    static_assert(std::is_same_v<decltype(_OriginalFunc), LegacyLoginOrigin>);
    handleLegacyLogin(*this, source, std::move(packet), _OriginalFunc);
}
#endif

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

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
bool HookManager::installLegacyLogin(ll::io::Logger& logger) {
    const int status = mHooks.ensure(NetworkHook::LegacyLogin, [] { return LatestLoginHook::hook(); });
    if (status == 0) return true;
    logger.error("MagicStar latest_login stage=hook_failed");
    return false;
}

bool HookManager::installLegacyWorld(ll::io::Logger& logger) {
    if (mHooks.ensure(NetworkHook::SingleSend, [] { return LatestStartGameSendHook::hook(); }) != 0) {
        logger.error("MagicStar latest_start_game stage=install_rejected");
        return false;
    }
    // A split broadcast calls the single-send trampoline directly.
    if (mHooks.ensure(NetworkHook::Broadcast, [] { return LatestRosterBroadcastHook::hook(); }) != 0) {
        logger.error("MagicStar latest_player_list stage=broadcast_install_rejected");
        return false;
    }
    return true;
}
#endif

} // namespace magicstar::native
