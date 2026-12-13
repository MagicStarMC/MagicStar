#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/ItemRegistryAccess.h"
#include "MagicStar/Native/LoadedBlockAccess.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/Native/P2168BackendBusiness.h"
#include "MagicStar/PacketAdapters/LoginFrame.h"

#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/Bedrock.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/packet/PlayStatusPacket.h"
#include "mc/network/packet/StartGamePacket.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/level/Level.h"

namespace magicstar {
namespace {

using Phase = P2168BackendPhase;
using Id = MinecraftPacketIds;
using Status = NetworkPeer::DataStatus;
using BusinessStatus = packet_adapters::P2168BackendBusinessStatus;
using PackSend = packet_adapters::P2193ServerSend;

[[nodiscard]] std::shared_ptr<BatchedNetworkPeer> FindNativePeer(NetworkSystem& network,
                                                                NetworkIdentifier const& source) {
    std::scoped_lock lock(*network.mConnectionsMutex);
    const auto* connection = network.getConnectionFromId(source);
    return connection ? connection->mBatchedPeer.lock() : nullptr;
}

[[nodiscard]] std::uint64_t ReadStartGameRuntimeId(std::string_view body) {
    std::size_t offset = 0;
    if (!packet_adapters::wire::readVarUInt<std::uint64_t>(body, offset)) return 0;
    return packet_adapters::wire::readVarUInt<std::uint64_t>(body, offset).value_or(0);
}

[[nodiscard]] bool IsInitializedPlayer(IngressSelection<BatchedNetworkPeer> const& connection,
                                       std::uint64_t runtimeId) {
    const auto level = ll::service::getLevel();
    const auto* player = level ? level->getRuntimePlayer(ActorRuntimeID{runtimeId}) : nullptr;
    return player && player->isPlayerInitialized() && player->getClientSubId() == SubClientId::PrimaryClient &&
           native::sessionIdentity(player->getNetworkIdentifier()) == connection.connection_identity;
}

} // namespace

P2168BackendSendSelection MagicStar::SelectP2168BackendSend(NetworkSystem& network,
                                                           NetworkIdentifier const& source) noexcept {
    try {
        auto peer = FindNativePeer(network, source);
        auto identity = native::sessionIdentity(source);
        std::scoped_lock lock(mIngressMutex);
        auto* record = mIngressConnections.findPeer(peer.get());
        if (!record) {
            const auto found = mIngressConnections.findIdentity(identity);
            if (found.status == IngressIdentityStatus::Collision) return {{}, Phase::Closing};
            if (found.record && found.record->reverse.phase != Phase::Native) {
                record = found.record;
                if (!peer) peer = IngressLedger::retain(found.address, *record);
            }
        }
        if (!record) return {{0, 0, std::move(peer), std::move(identity)}, Phase::Native};

        IngressSelection<BatchedNetworkPeer> connection{
            record->protocol, record->sequence, std::move(peer), std::move(identity)};
        const auto& reverse = record->reverse;
        if (reverse.phase == Phase::Native) return {std::move(connection), Phase::Native};
        if (mIngressConnections.findUnique(connection) != record) return {{}, Phase::Closing};
        return {std::move(connection), reverse.phase, reverse.publication, mP2168TargetDefinitions,
                reverse.announcedRuntimeId};
    } catch (...) {
        return {{}, Phase::Closing};
    }
}

bool MagicStar::IsP2168BackendSendCurrent(NetworkSystem& network, NetworkIdentifier const& source,
                                         P2168BackendSendSelection const& expected) noexcept {
    const auto current = SelectP2168BackendSend(network, source);
    return current.phase == expected.phase && current.publication == expected.publication &&
           current.definitions == expected.definitions && current.announcedRuntimeId == expected.announcedRuntimeId &&
           current.connection.protocol == expected.connection.protocol &&
           current.connection.sequence == expected.connection.sequence &&
           current.connection.connection_identity == expected.connection.connection_identity &&
           SameIngressPeer(current.connection.peer, expected.connection.peer);
}

MagicStar::IngressRecord* MagicStar::FindP2168BackendSendLocked(P2168BackendSendSelection const& selected) {
    auto* record = mIngressConnections.findUnique(selected.connection);
    if (!record || record->reverse.phase != selected.phase ||
        record->reverse.publication != selected.publication || mP2168TargetDefinitions != selected.definitions ||
        record->reverse.announcedRuntimeId != selected.announcedRuntimeId) return nullptr;
    return record;
}

bool MagicStar::ArmP2168BackendSend(P2168BackendSendSelection const& selected, Packet const& packet,
                                   packet_adapters::P2168PreparedBusinessEgress const* delivery) noexcept {
    try {
        const auto id = packet.getId();
        std::uint64_t startRuntime = 0;
        if (id == Id::StartGame) {
            if (!delivery) return false;
            startRuntime = static_cast<StartGamePacket const&>(packet).mRuntimeId.get().rawID;
            if (startRuntime == 0 || ReadStartGameRuntimeId(delivery->body()) != startRuntime) return false;
        } else if (id == Id::Respawn) {
            if (!delivery || selected.announcedRuntimeId == 0) return false;
            const auto respawn = packet_adapters::ReadBootstrapRespawn(delivery->body());
            if (!respawn || (respawn->player_runtime_id != 0 && respawn->player_runtime_id != selected.announcedRuntimeId))
                return false;
        }
        std::scoped_lock lock(mIngressMutex);
        auto* record = FindP2168BackendSendLocked(selected);
        if (!record) return false;
        if (selected.phase == Phase::Closing) return id == Id::Disconnect;
        if (mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active) return false;
        auto& reverse = record->reverse;
        const auto& identity = record->identity;

        if (id == Id::NetworkSettings) {
            if (reverse.settingsSent) return false;
            reverse.settingsSent = true;
            return true;
        }
        if (id == Id::ServerToClientHandshake) {
            return selected.phase == Phase::Authenticating && reverse.packs.acceptServerSend(PackSend::Challenge, {});
        }
        if (id == Id::PlayStatus) {
            const auto status = static_cast<PlayStatusPacket const&>(packet).mStatus;
            if (status == PlayStatus::LoginSuccess) {
                if (selected.phase != Phase::Authenticating || !reverse.packs.acceptServerSend(PackSend::LoginSuccess, {}) ||
                    !mSessions.markAuthenticated(identity.ownerKey, identity.connectionToken, 2225)) return false;
                reverse.phase = Phase::Packs;
                return true;
            }
            if (status == PlayStatus::PlayerSpawn) {
                if ((selected.phase != Phase::Joining && selected.phase != Phase::Ready) ||
                    selected.announcedRuntimeId == 0 || !reverse.publication->RegistrySnapshot()) return false;
                reverse.spawnSent = true;
                return true;
            }
            return selected.phase == Phase::Authenticating;
        }
        if (id == Id::Disconnect) {
            reverse.phase = Phase::Closing;
            (void)mSessions.markClosing(identity.ownerKey, identity.connectionToken);
            return true;
        }
        if (selected.phase == Phase::Packs && delivery) {
            switch (id) {
            case Id::ResourcePacksInfo:
                if (!reverse.packs.acceptServerSend(PackSend::Info, delivery->body())) return false;
                reverse.packInfoSent = true;
                return true;
            case Id::ResourcePackStack: return reverse.packs.acceptServerSend(PackSend::Stack, delivery->body());
            case Id::ResourcePackDataInfo: return reverse.packs.acceptServerSend(PackSend::DataInfo, delivery->body());
            case Id::ResourcePackChunkData: return reverse.packs.acceptServerSend(PackSend::Chunk, delivery->body());
            default: return false;
            }
        }
        if (id == Id::StartGame) {
            if (selected.phase != Phase::Joining || selected.announcedRuntimeId != 0 || reverse.pendingStartGame != 0)
                return false;
            reverse.pendingStartGame = startRuntime;
        } else if (id == Id::ItemRegistryPacket && selected.announcedRuntimeId == 0) {
            return false;
        }
        return true;
    } catch (...) {
        return false;
    }
}

void MagicStar::AbortP2168BackendSend(P2168BackendSendSelection const& selected) noexcept {
    try {
        std::scoped_lock lock(mIngressMutex);
        if (auto* record = mIngressConnections.findExact(selected.connection)) {
            record->reverse.phase = Phase::Closing;
            (void)mSessions.markClosing(record->identity.ownerKey, record->identity.connectionToken);
        }
    } catch (...) {}
}

void MagicStar::CommitP2168BackendSend(NetworkSystem& network, NetworkIdentifier const& source,
                                       P2168BackendSendSelection const& selected, Packet const& packet,
                                       packet_adapters::P2168PreparedBusinessEgress const* delivery) noexcept {
    try {
        const auto id = packet.getId();
        const bool spawn = id == Id::PlayStatus &&
            static_cast<PlayStatusPacket const&>(packet).mStatus == PlayStatus::PlayerSpawn;
        if (id != Id::NetworkSettings && id != Id::StartGame && id != Id::ItemRegistryPacket && !spawn) return;
        if (!SameIngressPeer(FindNativePeer(network, source), selected.connection.peer)) return;
        {
            std::scoped_lock lock(mIngressMutex);
            auto* record = mIngressConnections.findUnique(selected.connection);
            if (!record || mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active) return;
            auto& reverse = record->reverse;
            if (id == Id::StartGame || id == Id::ItemRegistryPacket) {
                if (!delivery || FindP2168BackendSendLocked(selected) != record) return;
            }
            if (id == Id::StartGame) {
                reverse.announcedRuntimeId = reverse.pendingStartGame;
                reverse.pendingStartGame = 0;
            } else if (id == Id::ItemRegistryPacket && !reverse.publication->AcknowledgeRegistryDelivery(*delivery)) {
                return;
            }
        }
        getSelf().getLogger().info("MagicStar p2168_backend_business stage=delivery_returned sequence={} id={}",
                                 selected.connection.sequence, static_cast<int>(id));
    } catch (...) {}
}

IngressSelection<BatchedNetworkPeer> MagicStar::CaptureP2168BackendReceive(BatchedNetworkPeer const* peer) {
    std::scoped_lock lock(mIngressMutex);
    const auto* record = mIngressConnections.findPeer(peer);
    if (!record || record->reverse.phase == Phase::Native) return {};
    return {record->protocol, record->sequence, IngressLedger::retain(peer, *record), record->identity};
}

Status MagicStar::ReceiveP2168BackendFrame(BatchedNetworkPeer const* peer, std::string& frame,
                                          IngressSelection<BatchedNetworkPeer> const& captured) noexcept {
    const bool routed = captured.protocol == 2225;
    try {
        std::unique_lock lock(mIngressMutex);
        auto* record = mIngressConnections.findPeer(peer);
        if (!routed) return record && record->reverse.phase != Phase::Native ? Status::NoData : Status::HasData;
        if (!captured.peer || !record || mIngressConnections.findUnique(captured) != record) return Status::NoData;
        auto& reverse = record->reverse;
        if (reverse.phase == Phase::SettingsOnly) {
            lock.unlock();
            getSelf().getLogger().info("MagicStar p2168_settings_probe stage=frame_blocked sequence={}", captured.sequence);
            return Status::BrokenData;
        }
        if (reverse.phase == Phase::Closing || mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active)
            return Status::BrokenData;
        std::size_t offset = 0;
        const auto header = packet_adapters::wire::readVarUInt<std::uint32_t>(frame, offset);
        if (!header || *header == 0 || *header > 0x3ffU) return Status::BrokenData;
        const std::string_view body(frame.data() + offset, frame.size() - offset);
        const auto& identity = record->identity;

        if (reverse.phase == Phase::AwaitingLogin) {
            const auto prefix = packet_adapters::InspectLoginPrefix(frame, captured.protocol);
            if (!reverse.settingsSent || prefix.status != packet_adapters::LoginFrameStatus::Ready ||
                !mSessions.markLoginForwarded(identity.ownerKey, identity.connectionToken, captured.protocol)) {
                lock.unlock();
                getSelf().getLogger().info("MagicStar p2168_backend_business stage=login_frame_rejected sequence={}",
                                         captured.sequence);
                return Status::BrokenData;
            }
            packet_adapters::SharedWriteLoginProtocolVersion(frame, prefix, ProtocolRegistry::kCanonicalProtocol);
            reverse.phase = Phase::Authenticating;
            return Status::HasData;
        }

        using ClientAction = packet_adapters::P2193ClientAction;
        if (reverse.phase == Phase::Authenticating)
            return reverse.packs.receive(*header, body) == ClientAction::Forward ? Status::HasData : Status::BrokenData;
        if (!mSessions.isAuthenticated(identity.ownerKey, identity.connectionToken, captured.protocol))
            return Status::BrokenData;
        if (*header == 340) {
            if (!reverse.packInfoSent || reverse.validationReadyForwarded || !body.empty()) return Status::NoData;
            reverse.validationReadyForwarded = true;
            return Status::HasData;
        }
        if (reverse.phase == Phase::Packs || *header == 129) {
            const auto action = reverse.packs.receive(*header, body);
            if (action == ClientAction::Reject) return Status::NoData;
            if (action == ClientAction::ForwardWithoutCache) frame[offset] = '\0';
            if (reverse.phase == Phase::Packs && reverse.packs.stackConfirmed()) reverse.phase = Phase::Joining;
            return Status::HasData;
        }
        if (reverse.phase != Phase::Joining && reverse.phase != Phase::Ready) return Status::NoData;
        if (reverse.announcedRuntimeId == 0 && *header != 115) return Status::NoData;
        switch (static_cast<Id>(*header)) {
        case Id::Interact:
        case Id::ContainerClose:
        case Id::CommandRequest:
            if (reverse.phase != Phase::Ready) return Status::NoData;
            break;
        default:
            break;
        }

        using Route = packet_adapters::P2168BackendBusinessDisposition;
        if (packet_adapters::P2168BackendBusinessIngressRoute(*header) == Route::Convert) {
            const auto worldThread = std::this_thread::get_id();
            if (reverse.phase != Phase::Ready || mP2168BackendLevelThread != worldThread)
                return Status::NoData;
            const auto runtimeId = reverse.announcedRuntimeId;
            const auto publication = reverse.publication;
            const auto binding = publication->RegistrySnapshot();
            lock.unlock();
            if (!binding || !IsInitializedPlayer(captured, runtimeId)) return Status::NoData;

            const packet_adapters::P2225ToP2168ItemAccess itemAccess{*binding, native::ResolveNumericItem};
            const packet_adapters::P2168LoadedBlockLookup loadedBlock =
                [runtimeId](const std::array<std::int32_t, 3>& coordinates) {
                    return native::ReadLoadedPlayerBlockNetworkId(runtimeId, coordinates);
                };
            std::string converted;
            if (packet_adapters::DispatchP2225BusinessToP2168(
                    *header, body, converted, &itemAccess, runtimeId, loadedBlock) !=
                BusinessStatus::Converted) return Status::NoData;
            std::string rewritten(frame.data(), offset);
            rewritten.append(converted);

            lock.lock();
            record = mIngressConnections.findUnique(captured);
            if (!record || mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active ||
                mP2168BackendLevelThread != worldThread || record->reverse.phase != Phase::Ready ||
                record->reverse.announcedRuntimeId != runtimeId || record->reverse.publication != publication ||
                binding != publication->RegistrySnapshot() ||
                !mSessions.isAuthenticated(captured.connection_identity.ownerKey,
                                           captured.connection_identity.connectionToken, captured.protocol))
                return Status::NoData;
            frame.swap(rewritten);
            return Status::HasData;
        }

        // BDS retains command authority and active window ownership.
        std::string verified;
        if (native::PrepareP2225NativeBusinessIngressForP2168(*header, body, verified) != BusinessStatus::VerifiedPassThrough)
            return Status::NoData;
        if (*header == 45) {
            const auto respawn = packet_adapters::ReadBootstrapRespawn(body);
            if (!respawn || respawn->player_runtime_id != reverse.announcedRuntimeId) return Status::NoData;
        } else if (*header == 113) {
            const auto runtimeId = packet_adapters::wire::readVarUInt<std::uint64_t>(frame, offset);
            if (reverse.phase != Phase::Joining || !reverse.spawnSent || !reverse.publication->RegistrySnapshot() ||
                runtimeId != reverse.announcedRuntimeId) return Status::NoData;
            reverse.phase = Phase::Ready;
            lock.unlock();
            getSelf().getLogger().info("MagicStar p2168_backend_business stage=initialization_forwarded sequence={}",
                                     captured.sequence);
        }
        return Status::HasData;
    } catch (...) {
        // An active connection owns all of its application frames until close.
        return routed ? Status::BrokenData : Status::NoData;
    }
}

} // namespace magicstar
