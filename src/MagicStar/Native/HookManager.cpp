#include "MagicStar/Native/HookManager.h"

#include "MagicStar/Native/BackendAbiValidator.h"
#include "MagicStar/Native/LocalWorld.h"
#include "MagicStar/Native/NetworkHookEntrypoints.h"

#include "ll/api/io/Logger.h"
#include "ll/api/memory/Hook.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "MagicStar/MagicStar.h"
#    include "MagicStar/Native/DiagnosticEnvironment.h"
#    include "MagicStar/Native/LoginReadLocation.h"
#    include "MagicStar/Native/LegacyLoginProof.h"
#    include "MagicStar/Native/P121WindowsLogin.h"
#    include "MagicStar/Native/P2259OnlineLogin.h"
#    include "MagicStar/Native/OfflineLogin.h"
#    include "MagicStar/Native/OfflineAccounts.h"
#    include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#    include "ll/api/mod/NativeMod.h"
#    include "mc/certificates/identity/PlayerAuthenticationType.h"
#    include "mc/certificates/identity/GameServerToken.h"
#    include "mc/certificates/identity/PlayerAuthenticationInfo.h"
#    include <filesystem>
#    include <Windows.h>
#    include "ll/api/service/Bedrock.h"
#    include "mc/deps/core/utility/ReadOnlyBinaryStream.h"
#    include "mc/network/ConnectionRequest.h"
#    include "mc/network/MinecraftPackets.h"
#    include "mc/network/IPacketSecurityController.h"
#    include "mc/network/NetworkConnection.h"
#    include <cstring>
#    include <mutex>
#    include <system_error>
#endif

#include <type_traits>
#include <utility>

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

static_assert(static_cast<int>(PlayerAuthenticationType::Full) == 0 &&
              static_cast<int>(PlayerAuthenticationType::Guest) == 1 &&
              static_cast<int>(PlayerAuthenticationType::SelfSigned) == 2);

using LoginReadResult = nonstd::expected<void, Bedrock::ErrorInfo<std::error_code>>;
using LoginReader = Bedrock::Result<void> (Packet::*)(ReadOnlyBinaryStream&, cereal::ReflectionCtx const&);
static std::uintptr_t loginReaderTarget = 0;

LL_TYPE_INSTANCE_HOOK(
    LoginPacketReadHook,
    ll::memory::HookPriority::Normal,
    Packet,
    loginReaderTarget,
    Bedrock::Result<void>,
    ReadOnlyBinaryStream& stream,
    cereal::ReflectionCtx const& context
) {
    static_assert(std::is_same_v<decltype(_OriginalFunc), LoginReader>);
    LatestConnectionSelection selected{pendingWindowsLogin.take(stream.mView, stream.mReadPointer)};
    auto& plugin = MagicStar::getInstance();
    auto lease = plugin.enterNativeCallback();
    const bool current = selected.peer && lease && mSenderSubId == SubClientId::PrimaryClient &&
                         plugin.IsLatestLoginCurrent(selected, LatestLoginState::Prepared);
    const auto read = [&] {
        LoginPlatformScope scope(current ? selected.protocol : 0);
        return origin(stream, context);
    };
    const bool legacy = current && verifyLegacyLogin && LegacyChainEnvelope(selected.protocol) != ChainEnvelope::Native;
    const bool bindPacket = legacy || selected.protocol == 2259 || (current && verifyLegacySelfSigned);
    if (!current || (!bindPacket && !P120ReadinessBit(selected.protocol) && !ObserveP121Login(selected.protocol))) return read();
    auto decoded = read();
    if (bindPacket && decoded) plugin.bindDecodedLogin(selected, *this);
    try {
        plugin.getSelf().getLogger().info(
            "MagicStar latest_login stage=native_read sequence={} protocol={} status={} code={}",
            selected.sequence, selected.protocol, decoded ? "decoded" : "failed",
            decoded ? 0 : decoded.error().code().value());
    } catch (...) {} // Never change the decoder result or log its context.
    return decoded;
}

// Both the decoder and the login validator call isWellFormed(). Only the
// Windows enum view changes. BDS verifies the original signed bytes.
LL_TYPE_INSTANCE_HOOK(
    LoginDevicePlatformHook,
    ll::memory::HookPriority::Normal,
    BaseConnectionRequest,
    &BaseConnectionRequest::getDeviceOS,
    BuildPlatform
) {
    static_assert(std::is_same_v<decltype(_OriginalFunc), decltype(&BaseConnectionRequest::getDeviceOS)>);
    const auto platform = origin();
    return platform == BuildPlatform::UwpDeprecated && LoginPlatformScope::translatesUwp(this)
               ? BuildPlatform::Win32 : platform;
}

thread_local LoginReadEvidence loginReadEvidence;
// The pinned runtime does not export the concrete controller's thunk. Arm the
// optional observer from the actual SDK interface on a bound connection.
std::uintptr_t loginReadLocationTarget = 0;

// Observe the error passed into the security controller, not a second read
// of the login and not the destructive consumePacketError diagnostic.
LL_TYPE_INSTANCE_HOOK(
    LoginReadLocationHook,
    ll::memory::HookPriority::Normal,
    IPacketSecurityController,
    loginReadLocationTarget,
    PacketViolationResponse,
    MinecraftPacketIds id,
    SubClientId subClient,
    LoginReadResult const& result,
    bool* newOrUpdated
) {
    static_assert(std::is_same_v<decltype(_OriginalFunc), decltype(&IPacketSecurityController::checkForViolation)>);
    if (id == MinecraftPacketIds::Login) {
        loginReadEvidence.clear();
        if (subClient == SubClientId::PrimaryClient && !result) {
            const auto& error = result.error();
            const auto& frames = error.mCallStack.mFrames;
            const auto location = [&](std::size_t i) noexcept -> LoginReadLocation {
                if (i >= frames.size()) return {};
                const auto& frame = frames[i].mFrame;
                return {frame.mFilenameHash, frame.mLine};
            };
            loginReadEvidence.remember(this, error.code(),
                                       std::chrono::steady_clock::now(), {location(0), location(1)});
        }
    }
    return origin(id, subClient, result, newOrUpdated);
}

// Observe only a prepared legacy Login. Neither the native context nor any
// connection identifier is formatted. Always pass the unchanged event to BDS.
LL_TYPE_INSTANCE_HOOK(
    LoginReadFailureHook,
    ll::memory::HookPriority::Normal,
    ServerNetworkHandler,
    &ServerNetworkHandler::$handlePacketViolation,
    void,
    std::shared_ptr<IPacketSecurityController> const& controller,
    std::error_code const& error,
    PacketViolationResponse response,
    MinecraftPacketIds packetId,
    std::string&& context,
    NetworkIdentifier const& source,
    SubClientId client,
    SubClientId sender,
    uint packetSize
) {
    static_assert(std::is_same_v<decltype(_OriginalFunc), decltype(&ServerNetworkHandler::$handlePacketViolation)>);
    if (packetId == MinecraftPacketIds::Login) {
        const auto trace = loginReadEvidence.take(controller.get(), error, std::chrono::steady_clock::now());
        try {
            auto& plugin = MagicStar::getInstance();
            if (auto lease = plugin.enterNativeCallback()) {
                const auto selected = plugin.SelectLatestConnection(source);
                if (selected.peer && packet_adapters::IsP1219xProtocol(selected.protocol) &&
                    plugin.IsLatestLoginCurrent(selected, LatestLoginState::Prepared)) {
                    const char* category = error.category() == std::generic_category() ? "generic" :
                                           error.category() == std::system_category() ? "system" : "other";
                    plugin.getSelf().getLogger().info(
                        "MagicStar latest_login stage=packet_violation sequence={} protocol={} "
                        "packet_id=1 error={} response={} category={}",
                        selected.sequence, selected.protocol, error.value(), static_cast<int>(response), category);
                    if (trace.cause) {
                        plugin.getSelf().getLogger().info(
                            "MagicStar latest_login stage=read_origin sequence={} protocol={} "
                            "cause={:016x}:{} caller={:016x}:{}",
                            selected.sequence, selected.protocol, trace.cause.file, trace.cause.line,
                            trace.caller.file, trace.caller.line);
                    }
                }
            }
        } catch (...) {}
    }
    origin(controller, error, response, packetId, std::move(context), source, client, sender, packetSize);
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

LL_TYPE_INSTANCE_HOOK(
    LegacyOnlineValidationHook,
    ll::memory::HookPriority::High,
    ServerNetworkHandler,
    &ServerNetworkHandler::$_validateLoginPacket,
    std::optional<PlayerAuthenticationInfo>,
    NetworkIdentifier const& source,
    LoginPacket const& packet
) {
    auto& plugin = MagicStar::getInstance();
    auto lease = plugin.enterNativeCallback();
    if (lease) {
        try {
            if (auto identity = plugin.takeVerifiedLogin(source, packet)) return legacyAccount(*identity);
            if (auto identity = plugin.takeOfflineLogin(source, packet)) return legacyAccount(*identity);
        } catch (...) {}
    }

    // Native validation owns its failures, including exceptions. Never retry it.
    auto result = origin(source, packet);
    if (!lease || !result) return result;
    try {
        const auto profile = plugin.resolveOfficialLogin(source, packet, result->Xuid.get());
        auto& logger = plugin.getSelf().getLogger();
        switch (profile.status) {
        case ProfileStatus::Bind:
        case ProfileStatus::Restore:
            result->AuthenticatedUuid = mce::UUID::fromString(profile.uuid);
            if (profile.status == ProfileStatus::Bind)
                logger.info("MagicStar offline_login stage=official_bound status=1 priority=offline existing_bds_profile=preserved");
            else
                logger.info("MagicStar offline_login stage=official_restored status=1");
            break;
        case ProfileStatus::Conflict:
            logger.warn("MagicStar offline_login stage=official_conflict identity=native");
            break;
        case ProfileStatus::WriteFailed:
        case ProfileStatus::Unavailable:
            logger.warn("MagicStar offline_login stage=official_failed reason={} identity=native",
                        profile.status == ProfileStatus::WriteFailed ? "write" : "read_or_format");
            break;
        case ProfileStatus::Native: break;
        }
    } catch (...) {
        try { plugin.getSelf().getLogger().warn("MagicStar offline_login stage=official_error"); } catch (...) {}
    }
    return result;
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

    if (localWorldOnly()) logger.info("MagicStar local lab admission enabled");
    logger.info("MagicStar F001 hooks {}: request-settings, connection-close, ingress-receive",
                reuseBaseHooks ? "reused" : "installed");
    return true;
}

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
void armLoginReadLocation(NetworkIdentifier const& source,
                          LatestConnectionSelection const& selected) noexcept {
    if (!selected.peer || !packet_adapters::IsP1219xProtocol(selected.protocol) ||
        !P1219xLoginObservationEnabled()) return;
    try {
        auto& plugin = MagicStar::getInstance();
        if (!plugin.IsLatestLoginCurrent(selected, LatestLoginState::AwaitingLogin)) return;
        std::shared_ptr<IPacketSecurityController> controller;
        if (auto network = ll::service::getNetworkSystem()) {
            std::scoped_lock lock(*network->mConnectionsMutex);
            if (const auto* conn = network->getConnectionFromId(source);
                conn && SameIngressPeer(conn->mBatchedPeer.lock(), selected.peer)) {
                controller = conn->mPacketSecurityController;
            }
        }
        if (!controller) return;

        // Apply at most one process-resident optional hook. No native or MagicStar
        // connection locks are held while the framework installs the detour.
        static std::mutex installMutex;
        std::unique_lock install(installMutex, std::try_to_lock);
        if (!install) return;
        static bool attempted = false;
        if (attempted) return;
        attempted = true;
        constexpr auto member = &IPacketSecurityController::checkForViolation;
        auto slot = ll::memory::getVtableIndex(member);
#if defined(_WIN32) && defined(_M_X64) && defined(__clang__)
        if (!slot) {
            // 26.60.9's helper recognizes long displacements only. Our nominal
            // clang-cl vcall thunk uses a short displacement of one pointer.
            constexpr unsigned char pinnedVcall[] = {0x48, 0x8b, 0x01, 0x48, 0x8b, 0x40, 0x08, 0x48, 0xff, 0xe0};
            const auto ourThunk = ll::memory::toFuncPtr(member);
            if (ourThunk && std::memcmp(ourThunk, pinnedVcall, sizeof(pinnedVcall)) == 0) slot = 1;
        }
#endif
        if (slot && *slot == 1) {
            const auto table = *reinterpret_cast<void* const* const*>(controller.get());
            loginReadLocationTarget = reinterpret_cast<std::uintptr_t>(table[*slot]);
        }
        const int status = loginReadLocationTarget ? LoginReadLocationHook::hook() : -1;
        plugin.getSelf().getLogger().info(
            "MagicStar latest_login stage=read_origin_install status={}", status);
    } catch (...) {} // Diagnostics are never admission criteria.
}

bool HookManager::installLegacyWindowsLogin(ll::io::Logger& logger) {
    const auto reader = mHooks.ensure(NetworkHook::LoginPacketRead, [] {
        // LoginPacket has multiple bases. LL can decode the single-word
        // member pointer on Packet, which owns the same virtual slot.
        static_assert(sizeof(LoginReader) == sizeof(void*));
        const auto slot = ll::memory::getVtableIndex(static_cast<LoginReader>(&Packet::_read));
        auto login = MinecraftPackets::createPacket(MinecraftPacketIds::Login);
        if (!slot || *slot != 16 || !login || login->getId() != MinecraftPacketIds::Login) return -1;
        auto table = *reinterpret_cast<void* const* const*>(login.get());
        loginReaderTarget = reinterpret_cast<std::uintptr_t>(table[*slot]);
        return loginReaderTarget ? LoginPacketReadHook::hook() : -1;
    });
    const auto platform = reader == 0
        ? mHooks.ensure(NetworkHook::LoginDevicePlatform, [] { return LoginDevicePlatformHook::hook(); }) : -1;
    if (reader == 0 && platform == 0) return true;
    logger.error("MagicStar legacy Windows login adapter unavailable: reader={} platform={}", reader, platform);
    return false;
}

bool HookManager::installLegacyLogin(ll::io::Logger& logger) {
    const auto path = std::filesystem::absolute(MagicStar::getInstance().getSelf().getModDir() / "LegacyLogin.dll");
    if (!verifyLegacyLogin && std::filesystem::exists(path)) {
        // The Go runtime and the resident validation hook live until process exit.
        const auto module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        const auto verify = module ? reinterpret_cast<VerifyLegacyLogin>(GetProcAddress(module, "VerifyLegacyLoginV1")) : nullptr;
        if (!verify || mHooks.ensure(NetworkHook::LegacyOnlineValidation, [] {
                return LegacyOnlineValidationHook::hook();
            }) != 0) {
            logger.error("MagicStar legacy_login stage=unavailable");
            return false;
        }
        verifyLegacyLogin = verify;
        verifyOnlineLogin = reinterpret_cast<VerifyOnlineLogin>(GetProcAddress(module, "VerifyOnlineLoginV1"));
        if (verifyOnlineLogin) {
            if (auto warm = reinterpret_cast<void (*)()>(GetProcAddress(module, "WarmOnlineKeysV1"))) warm();
        }
        verifyOfflineLogin = reinterpret_cast<VerifyOfflineLogin>(GetProcAddress(module, "VerifyOfflineLoginV1"));
        verifyLegacySelfSigned = reinterpret_cast<VerifyOfflineLogin>(GetProcAddress(module, "VerifyLegacySelfSignedV1"));
        logger.info("MagicStar legacy_login stage=ready offline_login={} legacy_self_signed={}",
                    verifyOfflineLogin ? "available" : "missing", verifyLegacySelfSigned ? "available" : "missing");
    }
    if (P1219xLoginObservationEnabled()) {
        try {
            const int observed = mHooks.ensure(NetworkHook::LoginReadFailure, [] { return LoginReadFailureHook::hook(); });
            logger.info("MagicStar latest_login stage=observation_install status={}", observed);
        } catch (...) {} // Optional observations must not gate the native handoff.
    }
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
