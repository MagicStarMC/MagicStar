#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/BroadcastTerrainSource.h"
#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "MagicStar/Native/PacketEgress.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/PacketAdapters/Common/InventoryFeedbackObservation.h"
#include "MagicStar/PacketAdapters/Common/LegacyMap.h"
#include "MagicStar/PacketAdapters/Common/LegacyScoreboard.h"
#include "MagicStar/PacketAdapters/P1001/P1001BodyPacket.h"
#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/PacketAdapters/P2168/P2168NativeBootstrap.h"
#include "MagicStar/PacketAdapters/P2225/P2225Disconnect.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/NetworkSystem.h"
#include "mc/network/packet/DisconnectPacket.h"
#include "mc/network/packet/InventoryContentPacket.h"
#include "mc/network/packet/InventorySlotPacket.h"
#include "mc/network/packet/PlayStatusPacket.h"

#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace magicstar {
namespace {

std::optional<packet_adapters::InventoryUpdateObservation> ReadNativeInventoryUpdate(
    MinecraftPacketIds id, Packet const& packet
) noexcept {
    if (id == MinecraftPacketIds::InventorySlot) {
        const auto& slot = static_cast<const InventorySlotPacket&>(packet);
        return packet_adapters::InventoryUpdateObservation{
            static_cast<std::uint8_t>(slot.mInventoryId), slot.mSlot};
    }
    if (id == MinecraftPacketIds::InventoryContent) {
        const auto& content = static_cast<const InventoryContentPacket&>(packet);
        const auto count = content.mSlots.get().size();
        if (std::in_range<std::uint32_t>(count)) {
            return packet_adapters::InventoryUpdateObservation{
                static_cast<std::uint8_t>(content.mInventoryId), static_cast<std::uint32_t>(count)};
        }
    }
    return {};
}

template <typename NativeSend>
void SendLegacyNetworkSettings(
    MagicStar& plugin, NetworkIdentifier const& source, Packet const& packet,
    SubClientId recipientSubId, LatestConnectionSelection const& selected,
    NativeSend& origin
) {
    if (selected.disposition != LatestStartGameDisposition::Negotiating ||
        recipientSubId != SubClientId::PrimaryClient ||
        packet.mSenderSubId != SubClientId::PrimaryClient || plugin.isStopping()) {
        return;
    }
    if (selected.protocol == 2193) {
        native::SendP2193Control(plugin, source, packet, recipientSubId, selected, origin);
        return;
    }
    if (plugin.IsLatestConnectionCurrent(source, selected))
        origin(source, packet, recipientSubId);
}

} // namespace

std::optional<LatestConnectionSelection> MagicStar::CaptureNativeInventoryFeedback(
    NetworkSystem& network, NetworkIdentifier const& source
) noexcept {
    if (ProtocolRegistry::kCanonicalProtocol != 2225) return {};
    try {
        LatestConnectionSelection observation;
        {
            std::scoped_lock lock(*network.mConnectionsMutex);
            if (const auto* connection = network.getConnectionFromId(source)) {
                observation.peer = connection->mBatchedPeer.lock();
            }
        }
        if (!observation.peer) return {};

        // NetherNet send identifiers can carry a different endpoint token than the ingress binding.
        std::scoped_lock lock(mIngressMutex);
        if (mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active) return {};
        const auto* record = mIngressConnections.findPeer(observation.peer.get());
        if (!record || record->protocol != ProtocolRegistry::kCanonicalProtocol || record->sequence == 0) return {};
        observation.protocol = record->protocol;
        observation.sequence = record->sequence;
        observation.connection_identity = record->identity;
        if (mIngressConnections.findUnique(observation) != record ||
            !mSessions.isAuthenticated(record->identity.ownerKey, record->identity.connectionToken,
                                       record->protocol)) return {};
        return observation;
    } catch (...) {
        return {};
    }
}

bool MagicStar::IsNativeInventoryObservationCurrent(LatestConnectionSelection const& selected) noexcept {
    if (ProtocolRegistry::kCanonicalProtocol != 2225 || selected.protocol != ProtocolRegistry::kCanonicalProtocol ||
        selected.disposition != LatestStartGameDisposition::PassOriginal || selected.sequence == 0 || !selected.peer) {
        return false;
    }
    try {
        std::scoped_lock lock(mIngressMutex);
        if (mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active) return false;

        const auto& identity = selected.connection_identity;
        return mIngressConnections.findUnique(selected) &&
               mSessions.isAuthenticated(identity.ownerKey, identity.connectionToken, selected.protocol);
    } catch (...) {
        return false;
    }
}

static void DispatchSelectedSend(
    MagicStar& plugin,
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId,
    LatestConnectionSelection const& selected,
    native::PacketSend const& origin,
    native::BroadcastTerrainReuse terrain
) {
    auto id = packet.getId();
    auto disposition = selected.disposition;
    if (disposition == LatestStartGameDisposition::PassOriginal) {
        std::optional<LatestConnectionSelection> observation;
        std::optional<packet_adapters::InventoryUpdateObservation> update;
        const bool isUpdate = id == MinecraftPacketIds::InventoryContent || id == MinecraftPacketIds::InventorySlot;
        if ((isUpdate || id == MinecraftPacketIds::ItemStackResponse) && recipientSubId == SubClientId::PrimaryClient &&
            packet.mSenderSubId == SubClientId::PrimaryClient && plugin.InventoryObservationEnabled()) {
            observation = plugin.CaptureNativeInventoryFeedback(origin.network, source);
            if (observation && isUpdate) update = ReadNativeInventoryUpdate(id, packet);
        }
        origin(source, packet, recipientSubId);
        if (observation && plugin.IsNativeInventoryObservationCurrent(*observation)) {
            if (update) {
                plugin.ObserveInventoryUpdate(*observation, id, *update);
            } else if (id == MinecraftPacketIds::ItemStackResponse) {
                try {
                    BinaryStream stream;
                    packet.write(stream);
                    const auto responses = packet_adapters::ReadInventoryResponseObservation(stream.mBuffer);
                    if (responses && plugin.IsNativeInventoryObservationCurrent(*observation)) {
                        plugin.ObserveInventoryResponses(*observation, *responses);
                    }
                } catch (...) {} // Observation must not affect the original send.
            }
        }
        return;
    }
    if (!selected.peer) { return; }
    if (selected.protocol == 2259) {
        plugin.SendP2259Packet(source, packet, recipientSubId, selected, origin);
        return;
    }
    if ((selected.protocol == 975 || UsesP944ItemBinding(selected.protocol)) && (recipientSubId != SubClientId::PrimaryClient ||
                                   packet.mSenderSubId != SubClientId::PrimaryClient)) return;
    if (id == MinecraftPacketIds::NetworkSettings) {
        SendLegacyNetworkSettings(plugin, source, packet, recipientSubId, selected, origin);
        return;
    }
    if (selected.protocol == 2193) {
        SendP2193Packet(plugin, source, packet, recipientSubId, selected, id, origin, terrain);
        return;
    }
    if (plugin.isStopping()) return;
    if (id == MinecraftPacketIds::PlayStatus || id == MinecraftPacketIds::Disconnect) {
        // Rejection emits these controls; routing them back into rejection would recurse.
        std::optional<packet_adapters::P1001BodyPacket> projected;
        const bool p1219x = packet_adapters::IsP1219xProtocol(selected.protocol);
        if (id == MinecraftPacketIds::Disconnect && (selected.protocol == 2168 || p1219x)) {
          try {
            BinaryStream stream;
            packet.write(stream);
            std::string target;
            if (p1219x ? packet_adapters::ProjectP2225DisconnectReasonToP1219x(stream.mBuffer, target)
                       : packet_adapters::ProjectP2225DisconnectReasonToP2168(stream.mBuffer, target)) {
              projected.emplace(packet, std::move(target));
            }
          } catch (...) {
            // Keep the native terminal control available if projection fails.
          }
        }
        if (plugin.IsLatestConnectionCurrent(source, selected)) {
          if (p1219x && id == MinecraftPacketIds::Disconnect) {
            const auto reason = static_cast<const DisconnectPacket&>(packet).mReason;
            try {
              plugin.getSelf().getLogger().info(
                  "MagicStar latest_login stage=disconnect sequence={} protocol={} reason={}",
                  selected.sequence, selected.protocol, static_cast<int>(reason));
            } catch (...) {}
          }
          if (selected.protocol == 924 && id == MinecraftPacketIds::Disconnect) {
            const auto reason = static_cast<const DisconnectPacket&>(packet).mReason;
            plugin.getSelf().getLogger().info("MagicStar p924_disconnect sequence={} reason={}",
                                             selected.sequence, static_cast<int>(reason));
          }
          const Packet& control = projected ? static_cast<const Packet&>(*projected) : packet;
          origin(source, control, recipientSubId);
          if (selected.protocol == 2168 && recipientSubId == SubClientId::PrimaryClient &&
              packet.mSenderSubId == SubClientId::PrimaryClient && id == MinecraftPacketIds::PlayStatus &&
              static_cast<const PlayStatusPacket&>(packet).mStatus == PlayStatus::PlayerSpawn) {
            plugin.MarkP2168SpawnForwarded(selected);
          }
        }
        return;
    }
    if (disposition == LatestStartGameDisposition::Negotiating) {
      return;
    }
    // A login-only 1001 canary can forward native login traffic before world
    // readiness. Prepared and closing records must not use that fallback.
    if (disposition == LatestStartGameDisposition::Reject &&
        !plugin.IsLatestLoginCurrent(selected, LatestLoginState::Forwarded)) {
      return;
    }
    if (selected.observeJoinSends) plugin.observeLatestJoinSend(selected, id);
    const auto wireId = static_cast<std::uint32_t>(id);
    if ((wireId == 67 || wireId == 108 || wireId == 112) &&
        (selected.protocol == 1001 || selected.protocol == 975 || UsesP944ItemBinding(selected.protocol))) {
        if (recipientSubId != SubClientId::PrimaryClient || packet.mSenderSubId != SubClientId::PrimaryClient ||
            disposition != LatestStartGameDisposition::Convert) return;
        try {
            BinaryStream stream;
            packet.write(stream);
            std::vector<std::string> bodies;
            if (wireId == 108) {
                if (!packet_adapters::ProjectLegacyScores(stream.mBuffer, bodies)) return;
            } else {
                auto& target = bodies.emplace_back();
                if (wireId == 67 ? !packet_adapters::ProjectLegacyMap(selected.protocol, stream.mBuffer, target)
                                 : !packet_adapters::ProjectLegacyScoreIdentities(stream.mBuffer, target)) return;
            }
            for (auto& body : bodies) {
                if (!plugin.IsLatestConnectionCurrent(source, selected)) return;
                origin(source, packet_adapters::P1001BodyPacket(packet, std::move(body)), recipientSubId);
            }
        } catch (...) { return; }
        return;
    }
    if (selected.protocol == 2168) {
        native::SendP2168Packet(plugin, source, packet, recipientSubId, selected, id, origin, terrain);
        return;
    }
    if (selected.protocol == 1001) {
        native::SendP1001Packet(plugin, source, packet, recipientSubId, selected, id, origin);
        return;
    }
    if (selected.protocol == 975) {
        plugin.SendP975Packet(source, packet, recipientSubId, selected, origin);
        return;
    }
    if (UsesP944ItemBinding(selected.protocol)) {
        plugin.SendP944Packet(source, packet, recipientSubId, selected, origin);
        return;
    }
    plugin.rejectLatestStartGame(source, recipientSubId, selected);
}

void native::DispatchLatestSend(
    MagicStar& plugin,
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId,
    LatestConnectionSelection const& captured,
    PacketSend const& origin,
    BroadcastTerrainReuse terrain
) {
    LatestConnectionSelection selected;
    try {
        // Earlier sends may publish a new binding for the same broadcast generation.
        selected = plugin.SelectLatestConnection(source);
        if (!selected.matchesRoute(captured)) return;
    } catch (...) { return; }
    DispatchSelectedSend(plugin, source, packet, recipientSubId, selected, origin, terrain);
}

void native::sendSingle(
    NetworkSystem& network,
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId,
    SingleSend sendOriginal
) {
    auto& plugin = MagicStar::getInstance();
    auto callback = plugin.enterNativeCallback();
    if (!callback && !plugin.isStopping()) {
        sendOriginal(network, source, packet, recipientSubId);
        return;
    }
    LatestConnectionSelection selected;
    try { selected = plugin.SelectLatestConnection(source); } catch (...) { return; }
    DispatchSelectedSend(plugin, source, packet, recipientSubId, selected,
        PacketSend{network, sendOriginal}, {});
}

} // namespace magicstar
#endif
