#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/BroadcastTerrainSource.h"
#include "MagicStar/Native/LegacyPacketObservation.h"
#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "MagicStar/Native/PacketEgress.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/Native/WindowsRoster.h"
#include "MagicStar/PacketAdapters/Common/InventoryFeedbackObservation.h"
#include "MagicStar/PacketAdapters/Common/LegacyAimAssist.h"
#include "MagicStar/PacketAdapters/Common/LegacyDataStore.h"
#include "MagicStar/PacketAdapters/Common/LegacyMap.h"
#include "MagicStar/PacketAdapters/Common/LegacyScoreboard.h"
#include "MagicStar/PacketAdapters/P1001/P1001BodyPacket.h"
#include "MagicStar/PacketAdapters/P120/P671ResourcePacks.h"
#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/PacketAdapters/P2168/P2168NativeBootstrap.h"
#include "MagicStar/PacketAdapters/P2225/P2225Disconnect.h"
#include "MagicStar/PacketAdapters/P944/P944Actor.h"
#include "MagicStar/PacketAdapters/P975/P975Actor.h"
#include "MagicStar/PacketAdapters/P975/P975ItemBinding.h"
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
#include "MagicStar/Runtime/MixedNativeLane.h"
#include "MagicStar/Native/DiagnosticEnvironment.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "mc/network/EncryptedNetworkPeer.h"
#endif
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

std::shared_ptr<BatchedNetworkPeer> native::CurrentBatchedPeer(NetworkSystem& network, NetworkIdentifier const& source) {
    std::scoped_lock lock(*network.mConnectionsMutex);
    if (const auto* connection = network.getConnectionFromId(source)) return connection->mBatchedPeer.lock();
    return {};
}

namespace {
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
void ObserveWorldEncryption(MagicStar& plugin, NetworkSystem& network, NetworkIdentifier const& source,
                            LatestConnectionSelection const& selected) noexcept try {
    static const bool enabled = native::DiagnosticRequested("MAGICSTAR_MIXED_PLAYER_OBSERVATION");
    if (!enabled) return;
    // Native pass-through selections omit the peer. Resolve it from the
    // authenticated connection without changing the send route.
    const auto nativeRoute = selected.disposition == LatestStartGameDisposition::PassOriginal
        ? plugin.CaptureNativeInventoryFeedback(network, source) : std::nullopt;
    if (selected.disposition == LatestStartGameDisposition::PassOriginal && !nativeRoute) return;
    const auto& route = nativeRoute ? *nativeRoute : selected;
    if (!route.sequence || !route.peer || (selected.sequence && selected.sequence != route.sequence)) return;
    std::shared_ptr<EncryptedNetworkPeer> encryption;
    {
        std::scoped_lock lock(*network.mConnectionsMutex);
        const auto* connection = network.getConnectionFromId(source);
        if (!connection || !SameIngressPeer(connection->mBatchedPeer.lock(), route.peer)) return;
        encryption = connection->mEncryptedPeer.lock();
    }
    // This describes the BDS application layer only. NetherNet transport
    // encryption has a different lifetime and is not inferred from this flag.
    const char* state = !encryption ? "absent" : encryption->isEncrypted() ? "active" : "inactive";
    if (nativeRoute ? !plugin.IsNativeInventoryObservationCurrent(route)
                    : !plugin.IsLatestConnectionCurrent(source, route)) return;
    plugin.getSelf().getLogger().info(
        "MagicStar world_encryption sequence={} protocol={} transport={} bedrock={}",
        route.sequence, route.protocol, static_cast<int>(source.mType), state);
} catch (...) {}

[[nodiscard]] bool CanDispatchMixedNativeLane(
    MagicStar& plugin, NetworkSystem& network, NetworkIdentifier const& source,
    LatestConnectionSelection const& selected, bool primary) noexcept {
    if (!FindMixedNativeRoute(selected.protocol)) return true;

    const auto lane = source.mType == NetworkIdentifier::Type::RakNet ? MixedNativeLane::RakNet :
                      source.mType == NetworkIdentifier::Type::NetherNet ? MixedNativeLane::NetherNet :
                      MixedNativeLane::Other;
    if (!selected.peer || selected.sequence == 0 ||
        !AllowsMixedNativeLane(true, selected.protocol, lane, primary)) return false;

    try {
        const auto nativePeer = native::CurrentBatchedPeer(network, source);
        // Rechecking the same native peer and captured ledger generation opens
        // only this dispatch. Native send later resolves the identifier again;
        // never hold its connection lock across conversion or origin calls.
        return SameIngressPeer(nativePeer, selected.peer) &&
               plugin.IsLatestConnectionCurrent(source, selected);
    } catch (...) {
        return false;
    }
}
#endif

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
    if (plugin.IsLatestConnectionCurrent(source, selected)) {
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
        if (!CanDispatchMixedNativeLane(plugin, origin.network, source, selected, true)) return;
#endif
        origin(source, packet, recipientSubId);
    }
}

} // namespace

bool native::PacketSend::matchesRecipient(
    MagicStar& plugin, NetworkIdentifier const& source, Packet const& packet, SubClientId subId,
    LatestConnectionSelection const& selected
) const noexcept {
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
    return CanDispatchMixedNativeLane(plugin, network, source, selected,
        subId == SubClientId::PrimaryClient && packet.mSenderSubId == SubClientId::PrimaryClient);
#else
    (void)plugin; (void)source; (void)packet; (void)subId; (void)selected;
    return true;
#endif
}

bool native::PacketSend::sendCurrent(
    MagicStar& plugin, NetworkIdentifier const& source, Packet const& packet, SubClientId subId,
    LatestConnectionSelection const& selected
) const {
    if (!matchesRecipient(plugin, source, packet, subId, selected)) return false;
    sendOriginal(network, source, packet, subId);
    return true;
}

bool native::SendP2193Current(
    MagicStar& plugin, NetworkIdentifier const& source, Packet const& packet, SubClientId subId,
    LatestConnectionSelection const& selected, PacketSend const& origin
) {
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
    // A conversion may have outlived its peer even when the ledger still has the old generation.
    if (selected.protocol != 2193) return false;
#endif
    return origin.sendCurrent(plugin, source, packet, subId, selected);
}

NativeBroadcastPeer<BatchedNetworkPeer> MagicStar::CaptureNativeBroadcast(
    std::shared_ptr<BatchedNetworkPeer> const& peer, LatestConnectionSelection const& selected
) noexcept try {
    std::scoped_lock lock(mIngressMutex);
    return mIngressConnections.captureNativeBroadcast(selected, peer, ProtocolRegistry::kCanonicalProtocol);
} catch (...) { return {}; }

std::optional<LatestConnectionSelection> MagicStar::CaptureNativeInventoryFeedback(
    NetworkSystem& network, NetworkIdentifier const& source
) noexcept {
    if (ProtocolRegistry::kCanonicalProtocol != 2225) return {};
    try {
        LatestConnectionSelection observation;
        observation.peer = native::CurrentBatchedPeer(network, source);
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

void MagicStar::SendLegacyAimAssist(
    NetworkIdentifier const& source, Packet const& packet, SubClientId subId,
    LatestConnectionSelection const& selected, native::PacketSend const& origin
) {
    using namespace packet_adapters;
    const auto id = static_cast<std::uint32_t>(packet.getId());
    const int protocol = selected.protocol;
    if ((id != 316 && id != 320) || !packet_adapters::detail::HasLegacyAimAssist(protocol) ||
        (id == 320 && protocol < 766) ||
        !IsCurrentLegacyWorldSelection(source, selected)) return;
    const auto current = [&]() -> IngressRecord* {
        auto* record = FindLegacyWorldRecord(selected.connection_identity, selected);
        if (!record || !record->startGameForwarded) return nullptr;
        if (protocol == 975) {
            if (record->p975_inventory.binding() != selected.p975_item_binding) return nullptr;
        } else if (record->p944_inventory.binding() != selected.p944_item_binding ||
                   (selected.p944_item_binding && selected.p944_item_binding->protocol() != protocol)) return nullptr;
        return record;
    };
    std::shared_ptr<const LegacyAimCatalog> previous, next;
    {
        std::scoped_lock lock(mIngressMutex);
        const auto* record = current();
        if (!record) return;
        previous = record->aimCatalog;
    }
    const auto omit = [&] {
        // Even an unrepresentable update can replace a preset with the same
        // name. Do not let a later Set select the client's stale definition.
        if (id == 320 && previous) {
            std::scoped_lock lock(mIngressMutex);
            if (auto* record = current(); record && record->aimCatalog == previous)
                record->aimCatalog.reset();
        }
        static native::LegacyPacketObservation omitted;
        omitted.note(getSelf(), protocol, id, "notification_omitted");
    };
    try {
        BinaryStream stream;
        packet.write(stream);
        std::string target;
        if (id == 316) {
            auto projected = ProjectLegacyAimAssist(protocol, stream.mBuffer, previous.get());
            if (!projected) return omit();
            target = std::move(*projected);
        } else {
            const auto item = [&](std::string_view key) {
                return protocol == 975 ? selected.p975_item_binding && selected.p975_item_binding->ContainsName(key)
                                      : selected.p944_item_binding && selected.p944_item_binding->ContainsName(key);
            };
            const auto actor = [protocol](std::string_view key) {
                if (protocol == 975) return packet_adapters::detail::P975KnownActor(key);
                return protocol <= 898 ? IsP121VanillaActor(protocol, key) : IsP944VanillaActor(key);
            };
            auto update = ProjectLegacyAimPresets(protocol, stream.mBuffer, previous.get(), item, actor);
            if (!update) return omit();
            next = std::make_shared<const LegacyAimCatalog>(std::move(update->catalog));
            target = std::move(update->body);
        }
        {
            std::scoped_lock lock(mIngressMutex);
            const auto* record = current();
            if (!record || record->aimCatalog != previous) return;
        }
        const P1001BodyPacket outgoing(packet, std::move(target));
        if (!origin.sendCurrent(*this, source, outgoing, subId, selected)) return omit();
        // A send can re-enter the plugin. Only publish against the generation
        // and catalog used to validate this update, after native submission.
        if (next) {
            std::scoped_lock lock(mIngressMutex);
            auto* record = current();
            if (!record || record->aimCatalog != previous) return;
            record->aimCatalog = std::move(next);
        }
#if MAGICSTAR_MANAGED_RAKNET_LAB
        static native::LegacyPacketObservation submitted;
        submitted.note(getSelf(), protocol, id, "aim_submitted");
#endif
    } catch (...) { omit(); }
}

static void DispatchSelectedSend(
    MagicStar& plugin,
    NetworkIdentifier const& source,
    Packet const& original,
    SubClientId recipientSubId,
    LatestConnectionSelection const& selected,
    native::PacketSend const& origin,
    native::BroadcastTerrainReuse terrain
) {
    auto id = original.getId();
    auto disposition = selected.disposition;
    std::shared_ptr<Packet> projected;
    if ((selected.sequence || origin.originalRecipient.sequence) && recipientSubId == SubClientId::PrimaryClient &&
        original.mSenderSubId == SubClientId::PrimaryClient) {
        const auto rosterProtocol = selected.sequence ? selected.protocol : ProtocolRegistry::kCanonicalProtocol;
        try {
            if (id == MinecraftPacketIds::AddPlayer) {
                if (!native::PrepareWindowsPlayer(original, rosterProtocol, projected)) return;
            } else if (id == MinecraftPacketIds::PlayerList
#if !defined(MAGICSTAR_SHARED_WORLD)
                       && !packet_adapters::SupportsP121Uwp(rosterProtocol)
#endif
            ) {
                // Shared sessions consume a serialized body. Cereal must
                // see a supported platform even for the UWP recipient.
                native::WindowsRoster roster;
                if (!roster.prepare(original)) return;
                projected = std::move(roster.projected);
            }
        } catch (...) { return; }
    }
    auto const& packet = projected ? *projected : original;
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
    if (id == MinecraftPacketIds::StartGame && recipientSubId == SubClientId::PrimaryClient)
        ObserveWorldEncryption(plugin, origin.network, source, selected);
#endif
    if (disposition == LatestStartGameDisposition::PassOriginal) {
        std::optional<LatestConnectionSelection> observation;
        std::optional<packet_adapters::InventoryUpdateObservation> update;
        const bool isUpdate = id == MinecraftPacketIds::InventoryContent || id == MinecraftPacketIds::InventorySlot;
        if ((isUpdate || id == MinecraftPacketIds::ItemStackResponse) && recipientSubId == SubClientId::PrimaryClient &&
            packet.mSenderSubId == SubClientId::PrimaryClient && plugin.InventoryObservationEnabled()) {
            observation = plugin.CaptureNativeInventoryFeedback(origin.network, source);
            if (observation && isUpdate) update = ReadNativeInventoryUpdate(id, packet);
        }
        if (origin.originalRecipient.peer) {
            // Projecting player data may reenter BDS after the route was selected.
            try {
                if (!plugin.IsLatestConnectionCurrent(source, selected) ||
                    !plugin.CaptureNativeBroadcast(origin.originalRecipient.peer, selected).matches(origin.originalRecipient) ||
                    !SameIngressPeer(native::CurrentBatchedPeer(origin.network, source), origin.originalRecipient.peer))
                    return;
            } catch (...) { return; }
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
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
    const bool primary = recipientSubId == SubClientId::PrimaryClient &&
                         packet.mSenderSubId == SubClientId::PrimaryClient;
    if (!CanDispatchMixedNativeLane(plugin, origin.network, source, selected, primary)) return;
#endif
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
#if defined(MAGICSTAR_SHARED_WORLD)
    if (id != MinecraftPacketIds::Disconnect &&
        plugin.sendSharedWorld(source, packet, recipientSubId, selected, origin)) return;
#endif
    const bool p120 = P120ReadinessBit(selected.protocol) != 0;
    const bool p120Failure = p120 && id == MinecraftPacketIds::PlayStatus &&
        packet_adapters::IsP120LoginFailure(static_cast<int>(static_cast<const PlayStatusPacket&>(packet).mStatus));
    if (p120 && id != MinecraftPacketIds::Disconnect && !p120Failure) {
        if (disposition != LatestStartGameDisposition::Convert) return;
        if (id == MinecraftPacketIds::Respawn &&
            plugin.TrySendP120InitialRespawn(source, packet, recipientSubId, selected, origin)) return;
        switch (selected.protocol) {
        case 622: plugin.SendP618Or622Packet(source, packet, recipientSubId, selected, origin); break;
        case 630: plugin.SendP630Packet(source, packet, recipientSubId, selected, origin); break;
        case 649: plugin.SendP649Packet(source, packet, recipientSubId, selected, origin); break;
        case 662: plugin.SendP662Packet(source, packet, recipientSubId, selected, origin); break;
        case 671: plugin.SendP671Packet(source, packet, recipientSubId, selected, origin); break;
        }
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
        const bool singleMessage = p120 || selected.protocol == 685 || selected.protocol == 686;
        if (id == MinecraftPacketIds::Disconnect && (selected.protocol == 2168 || p1219x || singleMessage)) {
          try {
            BinaryStream stream;
            packet.write(stream);
            std::string target;
            const auto project = p120 && selected.protocol < 622 ? packet_adapters::ProjectDisconnectBefore622 :
                p120 ? packet_adapters::ProjectP2225DisconnectToP120 :
                singleMessage ? packet_adapters::ProjectP2225DisconnectToP686 :
                p1219x ? packet_adapters::ProjectP2225DisconnectReasonToP1219x :
                         packet_adapters::ProjectP2225DisconnectReasonToP2168;
            if (project(stream.mBuffer, target)) {
              projected.emplace(packet, std::move(target));
            }
          } catch (...) {
            // Keep the native terminal control available if projection fails.
          }
        }
        if (plugin.IsLatestConnectionCurrent(source, selected)) {
          if ((p120 || p1219x || (selected.protocol <= 766 && packet_adapters::P121ReadinessBit(selected.protocol))) &&
              id == MinecraftPacketIds::Disconnect) {
            const auto reason = static_cast<const DisconnectPacket&>(packet).mReason;
            try {
              plugin.getSelf().getLogger().info(
                  "MagicStar latest_login stage=disconnect sequence={} protocol={} reason={}",
                  selected.sequence, selected.protocol, static_cast<int>(reason));
            } catch (...) {}
          }
          // A two-string native body cannot be a fallback on the 1.20 wire.
          if (p120 && id == MinecraftPacketIds::Disconnect && !projected) return;
          if (selected.protocol == 924 && id == MinecraftPacketIds::Disconnect) {
            const auto reason = static_cast<const DisconnectPacket&>(packet).mReason;
            plugin.getSelf().getLogger().info("MagicStar p924_disconnect sequence={} reason={}",
                                             selected.sequence, static_cast<int>(reason));
          }
          const Packet& control = projected ? static_cast<const Packet&>(*projected) : packet;
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
          if (!CanDispatchMixedNativeLane(plugin, origin.network, source, selected, primary)) return;
#endif
          origin(source, control, recipientSubId);
          if ((selected.protocol == 2168 || selected.protocol == 1001 || selected.protocol == 975 ||
               selected.protocol == 685 || selected.protocol == 686 ||
               (selected.protocol >= 776 && UsesP944ItemBinding(selected.protocol))) &&
              recipientSubId == SubClientId::PrimaryClient &&
              packet.mSenderSubId == SubClientId::PrimaryClient && id == MinecraftPacketIds::PlayStatus &&
              static_cast<const PlayStatusPacket&>(packet).mStatus == PlayStatus::PlayerSpawn) {
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
            if (!CanDispatchMixedNativeLane(plugin, origin.network, source, selected, primary)) return;
#endif
            plugin.MarkLegacySpawnForwarded(selected);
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
    if ((wireId == 330 || (wireId >= 333 && wireId <= 336)) &&
        packet_adapters::HasLegacyDataDrivenScreen(selected.protocol)) {
        if (recipientSubId != SubClientId::PrimaryClient || packet.mSenderSubId != SubClientId::PrimaryClient)
            return;
        try {
            if (!plugin.CanSendLegacyDataDrivenUi(selected)) return;
            BinaryStream stream;
            packet.write(stream);
            std::string target;
            if (wireId == 330) {
                if (!packet_adapters::ValidateLegacyDataStoreBatch(selected.protocol, stream.mBuffer)) return;
                target = std::move(stream.mBuffer);
            } else if (!packet_adapters::ProjectLegacyDataDrivenScreen(
                            selected.protocol, wireId, stream.mBuffer, target)) return;
            const packet_adapters::P1001BodyPacket outgoing(packet, std::move(target));
            if (plugin.CanSendLegacyDataDrivenUi(selected) && plugin.IsLatestConnectionCurrent(source, selected))
                (void)origin.sendCurrent(plugin, source, outgoing, recipientSubId, selected);
        } catch (...) {}
        return;
    }
    if ((wireId == 316 || wireId == 320) && (selected.protocol == 975 || UsesP944ItemBinding(selected.protocol))) {
        if (disposition == LatestStartGameDisposition::Convert)
            plugin.SendLegacyAimAssist(source, packet, recipientSubId, selected, origin);
        return;
    }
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
                const packet_adapters::P1001BodyPacket outgoing(packet, std::move(body));
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
                if (!CanDispatchMixedNativeLane(plugin, origin.network, source, selected, primary)) return;
#endif
                origin(source, outgoing, recipientSubId);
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
    PacketSend origin{network, sendOriginal};
    std::unique_ptr<NetworkIdentifier> snapshot;
    try {
        selected = plugin.SelectLatestConnection(source);
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
        if (selected.disposition == LatestStartGameDisposition::PassOriginal &&
            (source.mType == NetworkIdentifier::Type::RakNet || source.mType == NetworkIdentifier::Type::NetherNet)) {
            const auto id = packet.getId();
            if (id == MinecraftPacketIds::AddPlayer || id == MinecraftPacketIds::PlayerList) {
                // The outbound ICE token may differ from the ingress token. Pin the original
                // native generation before player projection can re-enter the network system.
                snapshot = snapshotOutboundIdentifier(source);
                if (!snapshot) return;
                origin.originalRecipient = plugin.CaptureNativeBroadcast(CurrentBatchedPeer(network, *snapshot), selected);
                if (!origin.originalRecipient.peer) return;
            }
        }
#endif
    } catch (...) { return; }
    DispatchSelectedSend(plugin, snapshot ? *snapshot : source, packet, recipientSubId, selected, origin, {});
}

} // namespace magicstar
#endif
