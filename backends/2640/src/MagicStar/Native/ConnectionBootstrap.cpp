#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/packet/RequestNetworkSettingsPacket.h"
#include "mc/network/packet/RequestNetworkSettingsPacketPayload.h"

#    include "ll/api/mod/NativeMod.h"

#include <cstddef>
#include <optional>
#include <utility>

namespace magicstar {
namespace {

static_assert(sizeof(RequestNetworkSettingsPacketPayload) == 4,
              "MagicStar requires the native RequestNetworkSettings payload layout");
static_assert(offsetof(RequestNetworkSettingsPacketPayload, mClientNetworkVersion) == 0,
              "MagicStar requires the protocol field at payload offset zero");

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
    auto& request = static_cast<RequestNetworkSettingsPacket&>(*packet);
    auto& plugin = MagicStar::getInstance();
    auto admission = plugin.enterNativeCallback();
    if (!admission) {
        origin(dispatcher, source, callback, packet);
        return;
    }
    const NativeBootstrapHeader header{request.mClientNetworkVersion, request.mSenderSubId};
    IngressSelection<BatchedNetworkPeer> captured;
    auto disposition = plugin.processRequest(source, header, captured);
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
    if (disposition == RequestDisposition::ForwardP2168Settings) {
        if (!plugin.IsP2168SettingsProbeCurrent(source, captured)) return;
        request.mClientNetworkVersion = ProtocolRegistry::kCanonicalProtocol;
        plugin.getSelf().getLogger().info(
            "MagicStar p2168_settings_probe stage=forward sequence={} client={} native={}",
            captured.sequence, captured.protocol, ProtocolRegistry::kCanonicalProtocol);
    }
    origin(dispatcher, source, callback, packet);
}

} // namespace magicstar
