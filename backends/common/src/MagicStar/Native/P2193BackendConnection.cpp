#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/Native/P2193BackendBusiness.h"
#include "MagicStar/PacketAdapters/LoginFrame.h"
#include "MagicStar/PacketAdapters/P2225MovementRequests.h"

#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/Bedrock.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/packet/PlayStatusPacket.h"
#include "mc/network/packet/StartGamePacket.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/level/Level.h"

#include <utility>

namespace magicstar {
namespace {

using Phase = P2193BackendConnectionPhase;
using Send = packet_adapters::P2193ServerSend;
using Status = NetworkPeer::DataStatus;

[[nodiscard]] std::shared_ptr<BatchedNetworkPeer> FindNativePeer(
    NetworkSystem& network, NetworkIdentifier const& source) {
    std::scoped_lock lock(*network.mConnectionsMutex);
    const auto* connection = network.getConnectionFromId(source);
    return connection ? connection->mBatchedPeer.lock() : nullptr;
}

[[nodiscard]] bool SameSendSelection(P2193BackendSendSelection const& first,
                                     P2193BackendSendSelection const& second) {
    return first.phase == second.phase && first.publication == second.publication &&
           first.announcedRuntimeId == second.announcedRuntimeId &&
           first.nativePlayerRuntimeId == second.nativePlayerRuntimeId &&
           first.connection.protocol == second.connection.protocol &&
           first.connection.sequence == second.connection.sequence &&
           first.connection.connection_identity == second.connection.connection_identity &&
           SameIngressPeer(first.connection.peer, second.connection.peer);
}

[[nodiscard]] bool IsInitializedPlayer(IngressSelection<BatchedNetworkPeer> const& connection,
                                       std::uint64_t runtimeId) {
    const auto level = ll::service::getLevel();
    const auto* player = level ? level->getRuntimePlayer(ActorRuntimeID{runtimeId}) : nullptr;
    return player && player->isPlayerInitialized() && player->getClientSubId() == SubClientId::PrimaryClient &&
           native::sessionIdentity(player->getNetworkIdentifier()) == connection.connection_identity;
}

} // namespace

bool MagicStar::IsP2193SettingsCurrent(NetworkIdentifier const& source,
                                       IngressSelection<BatchedNetworkPeer> const& captured) noexcept {
    try {
        const auto network = ll::service::getNetworkSystem();
        if (!network || !captured.peer || !SameIngressPeer(FindNativePeer(*network, source), captured.peer))
            return false;
        Phase phase;
        {
            std::scoped_lock lock(mIngressMutex);
            if (mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active) return false;
            const auto* record = mIngressConnections.findUnique(captured);
            if (!record) return false;
            phase = record->reverse.phase;
            if (phase != Phase::SettingsProbe && phase != Phase::AwaitingLogin) return false;
        }
        getSelf().getLogger().info("MagicStar p2193_backend_business stage={} protocol={}",
                                 phase == Phase::SettingsProbe ? "settings_probe_forward" : "settings_forward",
                                 captured.protocol);
        return true;
    } catch (...) {
        return false;
    }
}

P2193BackendSendSelection MagicStar::SelectP2193BackendSend(NetworkSystem& network,
                                                          NetworkIdentifier const& source) noexcept {
    try {
        auto peer = FindNativePeer(network, source);
        auto identity = native::sessionIdentity(source);
        std::scoped_lock lock(mIngressMutex);
        auto* record = mIngressConnections.findPeer(peer.get());
        if (!record) {
            // A closing peer can disappear from NetworkSystem before its terminal send.
            const auto match = mIngressConnections.findIdentity(identity);
            if (match.status == IngressIdentityStatus::Collision) {
                return {{2225, 0, {}, std::move(identity)}, Phase::Closing};
            }
            if (match.record && match.record->reverse.phase != Phase::Native) {
                record = match.record;
                if (!peer) peer = IngressLedger::retain(match.address, *record);
            }
        }
        if (!record) return {{0, 0, std::move(peer), std::move(identity)}, Phase::Native};

        IngressSelection<BatchedNetworkPeer> connection{record->protocol, record->sequence,
                                                       std::move(peer), std::move(identity)};
        const auto& reverse = record->reverse;
        if (reverse.phase == Phase::Native) return {std::move(connection), Phase::Native};
        if (mIngressConnections.findUnique(connection) != record || isStopping()) {
            return {std::move(connection), Phase::Closing};
        }
        return {std::move(connection), reverse.phase, reverse.publication,
                reverse.announcedRuntimeId, reverse.nativePlayerRuntimeId};
    } catch (...) {
        return {{}, Phase::Closing};
    }
}

bool MagicStar::IsP2193BackendSendCurrent(NetworkSystem& network, NetworkIdentifier const& source,
                                         P2193BackendSendSelection const& expected) noexcept {
    return SameSendSelection(SelectP2193BackendSend(network, source), expected);
}

MagicStar::IngressRecord* MagicStar::FindP2193BackendSendLocked(P2193BackendSendSelection const& selection) {
    auto* record = mIngressConnections.findUnique(selection.connection);
    if (!record || record->reverse.phase != selection.phase ||
        record->reverse.publication != selection.publication ||
        record->reverse.announcedRuntimeId != selection.announcedRuntimeId ||
        record->reverse.nativePlayerRuntimeId != selection.nativePlayerRuntimeId) return nullptr;
    return record;
}

bool MagicStar::ArmP2193BackendSend(P2193BackendSendSelection const& selection, Packet const& packet,
                                   packet_adapters::P2193PreparedBusinessEgress const* delivery) noexcept {
    using Id = MinecraftPacketIds;
    try {
        if (selection.phase == Phase::SettingsProbe || selection.phase == Phase::Closing) return true;
        const auto id = packet.getId();
        std::optional<PlayStatus> playStatus;
        if (id == Id::PlayStatus) playStatus = static_cast<PlayStatusPacket const&>(packet).mStatus;
        if (id == Id::StartGame) {
            if (!delivery || selection.phase != Phase::Joining || selection.announcedRuntimeId != 0) return false;
            const auto& startGame = static_cast<StartGamePacket const&>(packet);
            std::size_t offset = 0;
            const auto entity = packet_adapters::wire::readVarUInt<std::uint64_t>(delivery->body(), offset);
            const auto runtime = packet_adapters::wire::readVarUInt<std::uint64_t>(delivery->body(), offset);
            const auto nativeRuntime = startGame.mRuntimeId.get().rawID;
            if (!entity || nativeRuntime == 0 || runtime != nativeRuntime) return false;
        } else if (id == Id::PlayerAction) {
            if (!delivery || selection.announcedRuntimeId == 0) return false;
            const auto action = packet_adapters::ReadP2225PlayerActionBody(delivery->body());
            if (!action || action->runtime_id != selection.announcedRuntimeId) return false;
        }
        std::scoped_lock lock(mIngressMutex);
        auto* record = FindP2193BackendSendLocked(selection);
        if (!record || mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active) return false;
        auto& reverse = record->reverse;
        const auto& identity = record->identity;
        if (id == Id::NetworkSettings && reverse.phase == Phase::AwaitingLogin) {
            if (reverse.settingsSent) return false;
            reverse.settingsSent = true;
        } else if (id == Id::ServerToClientHandshake && reverse.phase == Phase::Authenticating) {
            return reverse.packs.acceptServerSend(Send::Challenge, {});
        } else if (playStatus == PlayStatus::LoginSuccess) {
            if (reverse.phase != Phase::Authenticating || !reverse.packs.acceptServerSend(Send::LoginSuccess, {}) ||
                !mSessions.markAuthenticated(identity.ownerKey, identity.connectionToken, 2225)) return false;
            reverse.phase = Phase::Packs;
        } else if (playStatus == PlayStatus::PlayerSpawn) {
            const bool initial = reverse.phase == Phase::Joining && reverse.announcedRuntimeId != 0 &&
                                 reverse.publication->RegistrySnapshot();
            if (!initial && reverse.phase != Phase::Ready) return false;
            reverse.spawnSent = true;
        } else if (id == Id::Disconnect) {
            reverse.phase = Phase::Closing;
            (void)mSessions.markClosing(identity.ownerKey, identity.connectionToken);
        } else if (id == Id::ItemRegistryPacket && reverse.announcedRuntimeId == 0) {
            return false;
        } else if (reverse.phase == Phase::Packs && delivery) {
            switch (id) {
            case Id::ResourcePacksInfo: return reverse.packs.acceptServerSend(Send::Info, delivery->body());
            case Id::ResourcePackStack: return reverse.packs.acceptServerSend(Send::Stack, delivery->body());
            case Id::ResourcePackDataInfo: return reverse.packs.acceptServerSend(Send::DataInfo, delivery->body());
            case Id::ResourcePackChunkData: return reverse.packs.acceptServerSend(Send::Chunk, delivery->body());
            default: return false;
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

void MagicStar::AbortP2193BackendSend(P2193BackendSendSelection const& selection) noexcept {
    try {
        std::scoped_lock lock(mIngressMutex);
        if (auto* record = mIngressConnections.findUnique(selection.connection)) {
            record->reverse.phase = Phase::Closing;
            (void)mSessions.markClosing(record->identity.ownerKey, record->identity.connectionToken);
        }
    } catch (...) {}
}

void MagicStar::CommitP2193BackendSend(NetworkSystem& network, NetworkIdentifier const& source,
                                      P2193BackendSendSelection const& selection, Packet const& packet,
                                      packet_adapters::P2193PreparedBusinessEgress const* delivery) noexcept {
    using Id = MinecraftPacketIds;
    try {
        if (!delivery) return;
        const auto id = packet.getId();
        if (id != Id::StartGame && id != Id::ItemRegistryPacket && id != Id::CraftingData) return;
        const auto startRuntime = id == Id::StartGame ? static_cast<StartGamePacket const&>(packet).mRuntimeId.get().rawID : 0;
        if (!SameIngressPeer(FindNativePeer(network, source), selection.connection.peer)) return;
        std::scoped_lock lock(mIngressMutex);
        auto* record = FindP2193BackendSendLocked(selection);
        if (!record || mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active) return;
        if (id == Id::StartGame) record->reverse.announcedRuntimeId = startRuntime;
        else if (id == Id::ItemRegistryPacket) (void)record->reverse.publication->AcknowledgeRegistryDelivery(*delivery);
        else (void)record->reverse.publication->AcknowledgeCraftingDelivery(*delivery);
    } catch (...) {}
}

IngressSelection<BatchedNetworkPeer> MagicStar::CaptureP2193BackendReceive(BatchedNetworkPeer const* peer) {
    std::scoped_lock lock(mIngressMutex);
    const auto* record = mIngressConnections.findPeer(peer);
    if (!record || record->reverse.phase == Phase::Native) return {};
    return {record->protocol, record->sequence, IngressLedger::retain(peer, *record), record->identity};
}

NetworkPeer::DataStatus MagicStar::ReceiveP2193BackendFrame(BatchedNetworkPeer const* peer, std::string& frame,
                                                           IngressSelection<BatchedNetworkPeer> const& captured) noexcept {
    bool routed = captured.protocol == 2225;
    try {
        std::unique_lock lock(mIngressMutex);
        auto* record = mIngressConnections.findPeer(peer);
        const auto deny = [&](Status status) { frame.clear(); return status; };
        if (!routed) {
            if (!record || record->reverse.phase == Phase::Native) return Status::HasData;
            return deny(Status::NoData);
        }
        const auto& connection = captured;
        if (!connection.peer || !record || mIngressConnections.findUnique(connection) != record)
            return deny(Status::NoData);
        auto& reverse = record->reverse;
        if (reverse.phase == Phase::SettingsProbe || reverse.phase == Phase::Closing ||
            mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active) return deny(Status::BrokenData);
        std::size_t offset = 0;
        const auto header = packet_adapters::wire::readVarUInt<std::uint32_t>(frame, offset);
        if (!header || *header == 0 || *header > 0x3ffU) return deny(Status::BrokenData);
        const std::string_view body(frame.data() + offset, frame.size() - offset);
        using Action = packet_adapters::P2193ClientAction;
        const auto& identity = connection.connection_identity;

        if (reverse.phase == Phase::AwaitingLogin) {
            const auto prefix = packet_adapters::InspectLoginPrefix(frame, 2225);
            if (!reverse.settingsSent || *header != 1 || prefix.status != packet_adapters::LoginFrameStatus::Ready ||
                !mSessions.markLoginForwarded(identity.ownerKey, identity.connectionToken, 2225))
                return deny(Status::BrokenData);
            // The native decoder and verifier receive the original ConnectionRequest bytes.
            packet_adapters::SharedWriteLoginProtocolVersion(frame, prefix, ProtocolRegistry::kCanonicalProtocol);
            reverse.phase = Phase::Authenticating;
            return Status::HasData;
        }
        if (reverse.phase == Phase::Authenticating)
            return reverse.packs.receive(*header, body) == Action::Forward ? Status::HasData : deny(Status::BrokenData);

        if (!mSessions.isAuthenticated(identity.ownerKey, identity.connectionToken, 2225)) return deny(Status::BrokenData);
        if (*header == 340 && reverse.initializationForwarded) return deny(Status::NoData);
        if (reverse.phase == Phase::Packs || *header == 129 || *header == 340) {
            const auto action = reverse.packs.receive(*header, body);
            if (action == Action::Reject) return deny(Status::NoData);
            if (action == Action::ForwardWithoutCache) frame[offset] = '\0';
            if (reverse.phase == Phase::Packs && reverse.packs.stackConfirmed()) reverse.phase = Phase::Joining;
            return Status::HasData;
        }

        const auto runtimeId = reverse.announcedRuntimeId;
        if (*header == 113) {
            packet_adapters::BootstrapControlFrame parsed;
            if (reverse.phase != Phase::Joining || !reverse.spawnSent || reverse.initializationForwarded ||
                runtimeId == 0 || !reverse.publication->RegistrySnapshot() ||
                packet_adapters::InspectBootstrapControlFrame(frame, parsed) != packet_adapters::BootstrapControlStatus::kValidated ||
                parsed.player_runtime_id != runtimeId) return deny(Status::NoData);
            reverse.initializationForwarded = true;
            return Status::HasData;
        }

        if (*header == 45) {
            const auto respawn = packet_adapters::ReadBootstrapRespawn(body);
            if (!respawn || runtimeId == 0 || respawn->state != 2 || respawn->player_runtime_id != runtimeId)
                return deny(Status::NoData);
        }
        const bool joinControl = *header == 45 || *header == 69 || *header == 115 || *header == 175 || *header == 312;
        const auto publication = reverse.publication;
        if (!publication || runtimeId == 0 || (!joinControl &&
            (!reverse.initializationForwarded || mP2193BackendLevelThread != std::this_thread::get_id())))
            return deny(Status::NoData);
        lock.unlock();

        if (!joinControl && !IsInitializedPlayer(connection, runtimeId)) return deny(Status::NoData);
        const auto binding = publication->RegistrySnapshot();
        std::string converted;
        const auto result = native::PrepareP2225NativeBusinessIngressForP2193(*header, body, *publication, runtimeId, converted);
        using BusinessStatus = packet_adapters::P2193BackendBusinessStatus;
        if (result != BusinessStatus::Converted && result != BusinessStatus::VerifiedPassThrough) return deny(Status::NoData);
        std::string rewritten;
        if (result == BusinessStatus::Converted) {
            rewritten.assign(frame.data(), offset);
            rewritten.append(converted);
        }

        lock.lock();
        record = mIngressConnections.findUnique(connection);
        if (!record || mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active ||
            (record->reverse.phase != Phase::Joining && record->reverse.phase != Phase::Ready) ||
            record->reverse.announcedRuntimeId != runtimeId || record->reverse.publication != publication ||
            binding != publication->RegistrySnapshot() ||
            !mSessions.isAuthenticated(identity.ownerKey, identity.connectionToken, 2225)) return deny(Status::NoData);
        const bool firstGameplay = !joinControl && record->reverse.phase == Phase::Joining;
        if (!joinControl) {
            if (!record->reverse.initializationForwarded || mP2193BackendLevelThread != std::this_thread::get_id())
                return deny(Status::NoData);
            record->reverse.phase = Phase::Ready;
            record->reverse.nativePlayerRuntimeId = runtimeId;
        }
        if (result == BusinessStatus::Converted) frame.swap(rewritten);
        lock.unlock();
        if (firstGameplay) {
            try {
                getSelf().getLogger().info("MagicStar p2193_backend_business stage=first_gameplay_forward id={}", *header);
            } catch (...) {}
        }
        return Status::HasData;
    } catch (...) {
        if (!routed) return Status::HasData;
        frame.clear();
        return Status::BrokenData;
    }
}

} // namespace magicstar
