#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/packet/RequestNetworkSettingsPacket.h"
#include "mc/network/packet/RequestNetworkSettingsPacketPayload.h"

#include <utility>

namespace magicstar {
namespace {
constexpr int kNativeRejectProtocol = 0;
}

NetworkPeer::DataStatus native::receiveIngress(
    BatchedNetworkPeer& peer,
    std::string& outData,
    std::shared_ptr<std::chrono::steady_clock::time_point> const& timepointPtr,
    IngressReceiveOrigin const& origin
) {
  auto& plugin = MagicStar::getInstance();
  auto callback = plugin.enterNativeCallback();
  if (!callback) {
    auto status = (peer.*origin)(outData, timepointPtr);
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    if (status == NetworkPeer::DataStatus::HasData && plugin.BlocksInactiveLegacyIngress(&peer)) {
      outData.clear();
      return NetworkPeer::DataStatus::BrokenData;
    }
#endif
    return status;
  }
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
  auto captured = plugin.CaptureLatestIngressSelection(&peer);
  using Status = NetworkPeer::DataStatus;
  // A rejected frame has already been consumed by the native peer. Keep
  // reading its batch without starving other peers on a long run of drops.
  for (unsigned consumed = 0; consumed < 16; ++consumed) {
    Status status;
    try {
      status = (peer.*origin)(outData, timepointPtr);
    } catch (...) {
      if (!captured.peer) throw;
      plugin.RejectLatestIngressSelection(captured);
      outData.clear();
      return Status::BrokenData;
    }
    if (status != Status::HasData) {
      if (status == Status::BrokenData && captured.protocol == 2168) {
        plugin.RejectLatestIngressSelection(captured);
      }
      return status;
    }
    plugin.observeIngress(&peer, outData, captured);
    status = plugin.prepareLatestIngressFrame(&peer, outData, captured);
    if (status == Status::HasData) return status;
    outData.clear();
    if (status == Status::BrokenData) return status;
    if (!plugin.IsLatestLoginCurrent(captured, LatestLoginState::Forwarded)) break;
  }
  return Status::NoData;
#else
    auto status = (peer.*origin)(outData, timepointPtr);
    if (status == NetworkPeer::DataStatus::HasData) {
        plugin.observeIngress(&peer, outData);
    }
    return status;
#endif
}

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
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    LatestConnectionSelection captured;
    auto disposition = plugin.processRequest(source, request, captured);
#else
    auto disposition = plugin.processRequest(source, request);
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
  LatestConnectionSelection captured;
  if (plugin.processLatestLogin(source, packet, captured)) {
    if (captured.peer &&
        !plugin.IsLatestLoginCurrent(captured, LatestLoginState::Forwarded)) {
      plugin.RejectLatestIngressSelection(captured);
      return;
    }
    try {
      (handler.*origin)(source, std::move(packet));
    } catch (...) {
      if (!captured.peer) {
        throw;
      }
      plugin.RejectLatestIngressSelection(captured);
    }
  }
}
#endif

} // namespace magicstar
