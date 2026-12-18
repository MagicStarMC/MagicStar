#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/ItemRegistryAccess.h"
#include "MagicStar/Native/LegacyPacketObservation.h"
#include "MagicStar/Native/PacketEgress.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/PacketAdapters/Common/LegacyOffhandFeedback.h"
#include "MagicStar/PacketAdapters/P1001/P1001BodyPacket.h"
#include "MagicStar/PacketAdapters/P1001/P1001InventoryTransaction.h"
#include "MagicStar/PacketAdapters/P1001/P1001ServerNotifications.h"
#include "MagicStar/PacketAdapters/P2225/P2225ActorData.h"
#include "MagicStar/PacketAdapters/P2225/P2225AddActor.h"
#include "MagicStar/PacketAdapters/P2225/P2225AddItemActor.h"
#include "MagicStar/PacketAdapters/P2225/P2225Animate.h"
#include "MagicStar/PacketAdapters/P2225/P2225BlockUpdates.h"
#include "MagicStar/PacketAdapters/P2225/P2225CameraPresets.h"
#include "MagicStar/PacketAdapters/P2225/P2225ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P2225/P2225CraftingData.h"
#include "MagicStar/PacketAdapters/P2225/P2225CreativeContent.h"
#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"
#include "MagicStar/PacketAdapters/P2225/P2225PlayerList.h"
#include "MagicStar/PacketAdapters/P2225/P2225PlayerMovement.h"
#include "MagicStar/PacketAdapters/P2225/P2225ResourcePacks.h"
#include "MagicStar/PacketAdapters/P2225/P2225Sound.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/network/MinecraftPacketIds.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace magicstar {

bool MagicStar::CanSendP1001Play(LatestConnectionSelection const& expected) {
    if (expected.protocol != 1001 || expected.disposition != LatestStartGameDisposition::Convert) return false;
    std::scoped_lock lock(mIngressMutex);
    const auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
    return record && record->startGameForwarded && record->startGameRuntimeId != 0 &&
           mSessions.isAuthenticated(record->identity.ownerKey, record->identity.connectionToken, 1001);
}

void native::SendP1001Packet(
    MagicStar& plugin, NetworkIdentifier const& source, Packet const& packet,
    SubClientId recipientSubId, LatestConnectionSelection const& selected,
    MinecraftPacketIds id, PacketSend const& origin
) {
    const auto disposition = selected.disposition;
    const auto wireId = static_cast<std::uint32_t>(id);
    using Route = packet_adapters::P1001NotificationRoute;
    using Status = packet_adapters::P1001NotificationStatus;
    const auto notification = packet_adapters::ClassifyP1001Notification(wireId);
    if (notification != Route::Unrouted) {
        if (recipientSubId != SubClientId::PrimaryClient || packet.mSenderSubId != SubClientId::PrimaryClient) return;
        static native::LegacyPacketObservation observation;
        try {
            const auto current = [&] {
                return (notification != Route::Play || plugin.CanSendP1001Play(selected)) &&
                       plugin.IsLatestConnectionCurrent(source, selected);
            };
            if (!current()) return;
            if (notification == Route::Omit) {
                observation.note(plugin.getSelf(), 1001, wireId, "notification_omitted");
                return;
            }
            if (disposition != LatestStartGameDisposition::Convert ||
                (notification == Route::Bootstrap && !plugin.IsLatestLoginCurrent(selected, LatestLoginState::Forwarded))) return;
            BinaryStream stream;
            packet.write(stream);
            std::string target;
            const auto status = packet_adapters::PrepareP1001Notification(
                wireId, stream.mBuffer, target, [](std::int16_t item) -> std::optional<std::int16_t> {
                    return native::ResolveNumericItem(item, 0) ? std::optional{item} : std::nullopt;
                }, [](std::string_view name) { return native::ResolveNamedItem(name, 0).has_value(); },
                selected.recipientRuntimeId);
            if (!current()) return;
            if (status == Status::Converted || status == Status::Preserved) {
                packet_adapters::P1001BodyPacket validated(packet, status == Status::Converted
                    ? std::move(target) : std::move(stream.mBuffer));
                (void)origin.sendCurrent(plugin, source, validated, recipientSubId, selected);
            } else {
                observation.note(plugin.getSelf(), 1001, wireId, status == Status::Omitted
                    ? "notification_omitted" : "notification_rejected");
            }
        } catch (...) {
            observation.note(plugin.getSelf(), 1001, wireId, "notification_rejected");
        }
        return;
    }
    if (id == MinecraftPacketIds::StartGame) {
        plugin.SendP1001StartGame(source, packet, recipientSubId, selected, origin);
        return;
    }
    if (id != MinecraftPacketIds::ResourcePacksInfo
        && id != MinecraftPacketIds::ResourcePackStack && id != MinecraftPacketIds::FullChunkData
        && id != MinecraftPacketIds::SubChunkPacket && id != MinecraftPacketIds::ClientCacheMissResponsePacket
        && id != MinecraftPacketIds::InventoryContent && id != MinecraftPacketIds::InventorySlot
        && id != MinecraftPacketIds::ItemStackResponse && id != MinecraftPacketIds::MovePlayer
        && id != MinecraftPacketIds::PlayerList && id != MinecraftPacketIds::InventoryTransaction
        && id != MinecraftPacketIds::PlayerEquipment
        && id != MinecraftPacketIds::Animate
        && id != MinecraftPacketIds::PlaySound && id != MinecraftPacketIds::ClientboundUpdateSoundData
        && id != MinecraftPacketIds::RecordStarted
        && id != MinecraftPacketIds::UpdateBlock && id != MinecraftPacketIds::UpdateBlockSynced
        && id != MinecraftPacketIds::UpdateSubChunkBlocks && id != MinecraftPacketIds::CameraPresets
        && id != MinecraftPacketIds::CreativeContent && id != MinecraftPacketIds::CraftingData
        && id != MinecraftPacketIds::SetActorData && id != MinecraftPacketIds::AddActor
        && id != MinecraftPacketIds::AddItemActor
        && id != MinecraftPacketIds::MoveDeltaActor) {
        if (plugin.IsLatestConnectionCurrent(source, selected))
            (void)origin.sendCurrent(plugin, source, packet, recipientSubId, selected);
        return;
    }
    std::optional<packet_adapters::P1001BodyPacket> converted;
    bool omitted = false;
    if (id == MinecraftPacketIds::PlayerList) {
        std::vector<packet_adapters::P1001BodyPacket> groups;
        bool prepared = false;
        try {
            if (disposition == LatestStartGameDisposition::Convert) {
                BinaryStream stream;
                packet.write(stream);
                std::vector<std::string> bodies;
                auto status = packet_adapters::convertP2225PlayerListToP1001(stream.mBuffer, bodies);
                if (status == packet_adapters::PlayerListConversionStatus::Converted) {
                    groups.reserve(bodies.size());
                    for (auto& body : bodies) { groups.emplace_back(packet, std::move(body)); }
                    prepared = true;
                } else {
                    plugin.getSelf().getLogger().warn(
                        "MagicStar latest_player_list stage=conversion_rejected status={} bytes={}",
                        static_cast<int>(status), stream.mBuffer.size());
                }
            }
        } catch (...) { prepared = false; }
        if (!prepared) { plugin.rejectLatestStartGame(source, recipientSubId, selected); return; }
        for (auto const& group : groups) {
            bool current = false;
            try {
                current = plugin.IsLatestConnectionCurrent(source, selected);
            } catch (...) {}
            if (!current) { plugin.rejectLatestStartGame(source, recipientSubId, selected); return; }
            if (!origin.sendCurrent(plugin, source, group, recipientSubId, selected)) return;
        }
        return;
    }
    if (id == MinecraftPacketIds::ClientCacheMissResponsePacket) {
        plugin.getSelf().getLogger().warn("MagicStar latest_chunks stage=conversion_rejected packet_id=136 status={}",
            static_cast<int>(packet_adapters::P2225ChunkConversionStatus::Unsupported));
        plugin.rejectLatestStartGame(source, recipientSubId, selected);
        return;
    }
    try {
        if (disposition == LatestStartGameDisposition::Convert) {
            BinaryStream stream;
            packet.write(stream);
            std::string target;
            bool success = false;
            int status = 0;
            if (id == MinecraftPacketIds::UpdateBlock || id == MinecraftPacketIds::UpdateBlockSynced
                       || id == MinecraftPacketIds::UpdateSubChunkBlocks) {
                auto conversion = packet_adapters::convertP2225BlockUpdateToP1001(
                    static_cast<std::uint32_t>(id), stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225ChunkConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::CameraPresets) {
                auto conversion = packet_adapters::convertP2225CameraPresetsToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::CameraPresetsStatus::Converted;
            } else if (id == MinecraftPacketIds::AddActor) {
                auto conversion = packet_adapters::convertP2225AddActorToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225ActorDataConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::AddItemActor) {
                auto conversion = packet_adapters::convertP2225AddItemActorToP1001(stream.mBuffer, target);
                omitted = conversion == packet_adapters::P2225ActorDataConversionStatus::Omitted;
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225ActorDataConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::SetActorData) {
                auto conversion = packet_adapters::convertP2225ActorDataToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225ActorDataConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::CraftingData) {
                packet_adapters::P2225CraftingDataDiagnostics diagnostics;
                auto conversion = packet_adapters::convertP2225CraftingDataToP1001(stream.mBuffer, target, &diagnostics);
                plugin.getSelf().getLogger().info(
                    "MagicStar latest_crafting stage=conversion status={} source={} retained={} absent_unlock={} unavailable={}",
                    static_cast<int>(conversion), diagnostics.sourceRecipeCount, diagnostics.retainedRecipeCount,
                    diagnostics.filteredAbsentUnlockCount, diagnostics.filteredUnavailableCount);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225InventoryConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::CreativeContent) {
                packet_adapters::P2225CreativeContentDiagnostics diagnostics;
                auto conversion = packet_adapters::convertP2225CreativeContentToP1001(stream.mBuffer, target, &diagnostics);
                if (diagnostics.unavailableBlockCount != 0) {
                    plugin.getSelf().getLogger().warn(
                        "MagicStar latest_creative stage=unavailable_block count={} first_block_id={} first_item_id={} known_source={} filtered_entries={} filtered_icons={}",
                        diagnostics.unavailableBlockCount, diagnostics.firstUnavailableBlockRuntimeId,
                        diagnostics.firstUnavailableItemNetworkId, diagnostics.firstUnavailableBlockKnownSource,
                        diagnostics.filteredEntryCount, diagnostics.filteredGroupIconCount);
                }
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225InventoryConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::PlaySound || id == MinecraftPacketIds::ClientboundUpdateSoundData
                       || id == MinecraftPacketIds::RecordStarted) {
                auto conversion = id == MinecraftPacketIds::PlaySound
                    ? packet_adapters::convertP2225PlaySoundToP1001(stream.mBuffer, target)
                    : id == MinecraftPacketIds::ClientboundUpdateSoundData
                        ? packet_adapters::convertP2225SoundUpdateToP1001(stream.mBuffer, target)
                        : packet_adapters::validateP2225RecordStartedForP1001(stream.mBuffer);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::SoundConversionStatus::Converted;
                omitted = conversion == packet_adapters::SoundConversionStatus::Omitted;
            } else if (id == MinecraftPacketIds::Animate) {
                auto conversion = packet_adapters::ProjectP2225LegacyAnimate(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::AnimateConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::PlayerEquipment) {
                auto conversion = packet_adapters::convertP2225MobEquipmentToP1001(
                    stream.mBuffer, target, selected.recipientRuntimeId);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225InventoryConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::InventoryTransaction) {
                if (recipientSubId == SubClientId::PrimaryClient && packet.mSenderSubId == SubClientId::PrimaryClient &&
                    packet_adapters::OmitLegacyOffhandShieldFeedback(
                        selected.protocol, selected.recipientRuntimeId, stream.mBuffer, native::ResolveNumericItem)) {
                    static native::LegacyPacketObservation observation;
                    if (plugin.IsLatestConnectionCurrent(source, selected))
                        observation.note(plugin.getSelf(), selected.protocol, wireId, "offhand_shield_feedback_omitted");
                    return;
                }
                auto conversion = packet_adapters::convertP2225InventoryTransactionToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225InventoryConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::MoveDeltaActor) {
                auto conversion = packet_adapters::convertP2225MoveActorDeltaToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::PlayerMovementConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::MovePlayer) {
                auto conversion = packet_adapters::convertP2225MovePlayerToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::PlayerMovementConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::ResourcePacksInfo) {
                auto conversion = packet_adapters::convertP2225ResourcePacksInfoToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::ResourcePackConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::FullChunkData || id == MinecraftPacketIds::SubChunkPacket) {
                std::uint32_t rejectionReasons = 0;
                packet_adapters::P2225ChunkDiagnostics diagnostics;
                auto conversion = id == MinecraftPacketIds::FullChunkData
                    ? packet_adapters::convertP2225LevelChunkToP1001(stream.mBuffer, target)
                    : packet_adapters::convertP2225SubChunkToP1001(stream.mBuffer, target, &rejectionReasons, &diagnostics);
                if (conversion != packet_adapters::P2225ChunkConversionStatus::Converted) {
                    auto const& rewrite = diagnostics.rewrite;
                    plugin.getSelf().getLogger().warn(
                        "MagicStar latest_chunks stage=projection_rejected reasons={} failure={} bytes={} entry={} entries={} payload_bytes={} layer={} bits={} palette_index={} palette_size={} source_id={} referenced_voxels={} failed_slots={} referenced_failed_slots={}",
                        rejectionReasons, static_cast<int>(diagnostics.failure), stream.mBuffer.size(),
                        diagnostics.entryIndex, diagnostics.entryCount, diagnostics.payloadBytes, rewrite.layerIndex,
                        rewrite.bitsPerBlock, rewrite.paletteIndex, rewrite.paletteSize, rewrite.sourceId,
                        rewrite.referencedVoxelCount, rewrite.failedSlots, rewrite.referencedFailedSlots);
                }
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225ChunkConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::InventoryContent || id == MinecraftPacketIds::InventorySlot
                       || id == MinecraftPacketIds::ItemStackResponse) {
                auto conversion = id == MinecraftPacketIds::InventoryContent
                    ? packet_adapters::convertP2225InventoryContentToP1001(stream.mBuffer, target)
                    : id == MinecraftPacketIds::InventorySlot
                        ? packet_adapters::convertP2225InventorySlotToP1001(stream.mBuffer, target)
                        : packet_adapters::convertP2225ItemStackResponseToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225InventoryConversionStatus::Converted;
            } else {
                success = packet_adapters::validateP2225ResourcePackStack(stream.mBuffer);
                status = success ? 0 : 1;
                if (success) { target = std::move(stream.mBuffer); }
            }
            if (success) {
                converted.emplace(packet, std::move(target));
            } else if (!omitted) {
                if (id == MinecraftPacketIds::MovePlayer) {
                    plugin.getSelf().getLogger().warn("MagicStar latest_move_player stage=format_rejected phase=s2c status={} bytes={}",
                        status, stream.mBuffer.size());
                } else {
                    plugin.getSelf().getLogger().warn("MagicStar latest_start_game stage=conversion_rejected packet_id={} status={} bytes={}",
                        static_cast<int>(id), status, stream.mBuffer.size());
                }
            }
        }
        if ((converted || omitted) && !plugin.IsLatestConnectionCurrent(source, selected)) {
            converted.reset();
            omitted = false;
        }
    } catch (...) { converted.reset(); omitted = false; }
    if (omitted) { return; }
    if (!converted) { plugin.rejectLatestStartGame(source, recipientSubId, selected); return; }
    if (!origin.sendCurrent(plugin, source, *converted, recipientSubId, selected)) return;
    if (id == MinecraftPacketIds::ResourcePacksInfo || id == MinecraftPacketIds::ResourcePackStack) {
        plugin.getSelf().getLogger().info("MagicStar latest_start_game stage=forwarded packet_id={}", static_cast<int>(id));
    }
}

} // namespace magicstar
#endif
