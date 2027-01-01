#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "MagicStar/Native/LocalWorld.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/packet/RequestNetworkSettingsPacket.h"
#include "mc/network/packet/RequestNetworkSettingsPacketPayload.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "MagicStar/Native/DiagnosticEnvironment.h"
#    include "MagicStar/Native/P121WindowsLogin.h"
#    include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#    include "ll/api/mod/NativeMod.h"
#    include "mc/network/ConnectionRequest.h"
#    include "mc/network/packet/LoginPacketPayload.h"
#endif

#include <cstddef>
#include <optional>
#include <utility>

namespace magicstar {
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
namespace native {
void armLoginReadLocation(NetworkIdentifier const&, LatestConnectionSelection const&) noexcept;
}
#endif
namespace {

static_assert(sizeof(RequestNetworkSettingsPacketPayload) == 4,
              "MagicStar requires the native RequestNetworkSettings payload layout");
static_assert(offsetof(RequestNetworkSettingsPacketPayload, mClientNetworkVersion) == 0,
              "MagicStar requires the protocol field at payload offset zero");

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
static_assert(sizeof(LoginPacketPayload) == 16);
static_assert(offsetof(LoginPacketPayload, mClientNetworkVersion) == 0);
#endif

constexpr int kNativeRejectProtocol = 0;

} // namespace

void native::handleRequestSettings(
    IPacketHandlerDispatcher const* dispatcher,
    NetworkIdentifier const& source,
    NetEventCallback& callback,
    std::shared_ptr<Packet>& packet,
    RequestSettingsOrigin const& origin
) {
    if (!packet) {
        return;
    }
    if (packet->getId() != MinecraftPacketIds::RequestNetworkSettings) {
        origin(dispatcher, source, callback, packet);
        return;
    }
    if (!acceptsWorldPeer(source)) return;
    auto& request = static_cast<RequestNetworkSettingsPacket&>(*packet);
    auto& plugin = MagicStar::getInstance();
    auto admission = plugin.enterNativeCallback();
    if (!admission) {
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        if (plugin.BlocksInactiveLegacyIngress(source)) return;
#endif
        origin(dispatcher, source, callback, packet);
        return;
    }
    const NativeBootstrapHeader header{request.mClientNetworkVersion, request.mSenderSubId};
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    LatestConnectionSelection captured;
    auto disposition = plugin.processRequest(source, header, captured);
#else
    auto disposition = plugin.processRequest(source, header);
#endif
    if (disposition == RequestDisposition::PassOriginal) {
        origin(dispatcher, source, callback, packet);
        return;
    }
    if (disposition == RequestDisposition::Drop) {
        return;
    }

    // The latest SDK exposes the dispatcher but cannot construct this packet's
    // native vtable. Reuse its payload for native rejection and restore it even
    // if dispatch throws; no packet escapes with a substituted protocol.
    auto const requestOwner = packet;
    struct RestoreClientVersion {
        RequestNetworkSettingsPacketPayload& payload;
        int original;
        ~RestoreClientVersion() { payload.mClientNetworkVersion = original; }
    } restore{request, request.mClientNetworkVersion};
    if (disposition == RequestDisposition::NativeVersionReject) {
        request.mClientNetworkVersion = kNativeRejectProtocol;
    }
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD || MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    if (disposition == RequestDisposition::ForwardCanonicalCanary) {
        request.mClientNetworkVersion = ProtocolRegistry::kCanonicalProtocol;
    }
#endif
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    if (captured.peer &&
        disposition == RequestDisposition::ForwardCanonicalCanary &&
        !plugin.IsLatestLoginCurrent(captured,
                                     LatestLoginState::AwaitingLogin)) {
      plugin.RejectLatestIngressSelection(captured);
      return;
    }
    if (disposition == RequestDisposition::ForwardCanonicalCanary) {
      armLoginReadLocation(source, captured);
    }
    try {
        origin(dispatcher, source, callback, packet);
    } catch (...) {
      if (!captured.peer) {
        throw;
      }
      plugin.RejectLatestIngressSelection(captured);
    }
#else
    origin(dispatcher, source, callback, packet);
#endif
}

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
void native::handleLegacyLogin(
    ServerNetworkHandler& handler,
    NetworkIdentifier const& source,
    std::shared_ptr<LoginPacket> packet,
    LegacyLoginOrigin const& origin
) {
  auto& plugin = MagicStar::getInstance();
  auto callback = plugin.enterNativeCallback();
  if (!callback) {
    if (!plugin.BlocksInactiveLegacyIngress(source)) (handler.*origin)(source, std::move(packet));
    return;
  }
  const auto header = packet
      ? std::optional{NativeBootstrapHeader{packet->mClientNetworkVersion, packet->mSenderSubId}}
      : std::nullopt;
  LatestConnectionSelection captured;
  const auto note = [&](const char* stage) noexcept {
    if (!captured.peer) return;
    try {
      plugin.getSelf().getLogger().info(
          "MagicStar latest_login stage={} sequence={} protocol={} native_protocol={}",
          stage, captured.sequence, captured.protocol, ProtocolRegistry::kCanonicalProtocol);
    } catch (...) {}
  };
  if (!plugin.processLatestLogin(source, header, captured)) {
    note("native_rejected");
    return;
  }
  if (captured.peer &&
      !plugin.IsLatestLoginCurrent(captured, LatestLoginState::Forwarded)) {
    plugin.RejectLatestIngressSelection(captured);
    note("native_rejected");
    return;
  }
  if (captured.peer && (P120ReadinessBit(captured.protocol) || ObserveP121Login(captured.protocol))) {
    note("native_enter");
  }
  try {
    // _validateBase repeats the platform check before verifying the signatures.
    BaseConnectionRequest const* request = captured.peer && packet ? packet->mConnectionRequest.get() : nullptr;
    if (captured.protocol == 2259 && request) {
      // Distinguish missing online credentials from a rejected full login without logging token contents.
      try {
        plugin.getSelf().getLogger().info(
            "MagicStar latest_login stage=auth_request sequence={} protocol=2259 auth_type={} has_server_token={}",
            captured.sequence, static_cast<int>(request->mAuthenticationType),
            !request->mUnverifiedGameServerToken->mValue.empty());
      } catch (...) {}
    }
    LoginPlatformScope scope(captured.protocol, request);
    (handler.*origin)(source, std::move(packet));
  } catch (...) {
    if (!captured.peer) throw;
    plugin.RejectLatestIngressSelection(captured);
    note("native_exception");
    return;
  }
  // A returned native call proves handoff only. Authentication may still fail.
  note("native_forward");
}
#endif

} // namespace magicstar
