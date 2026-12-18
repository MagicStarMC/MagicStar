#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/BroadcastTerrainSource.h"
#include "MagicStar/Native/LegacyPacketObservation.h"
#include "MagicStar/Native/LegacyLocatorBar.h"
#include "MagicStar/Native/PacketEgress.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/PacketAdapters/P1001/P1001BodyPacket.h"
#include "MagicStar/PacketAdapters/Common/LegacyOptionalPackets.h"
#include "MagicStar/PacketAdapters/P2168/P2168OptionalBootstrap.h"
#include "MagicStar/PacketAdapters/P2193/P2193Camera.h"
#include "MagicStar/PacketAdapters/P2193/P2193ChatCommands.h"
#include "MagicStar/PacketAdapters/P2193/P2193DataDrivenUi.h"
#include "MagicStar/PacketAdapters/P2193/P2193InventoryFeedback.h"
#include "MagicStar/PacketAdapters/P2193/P2193PackControls.h"
#include "MagicStar/PacketAdapters/P2193/P2193PlayerControls.h"
#include "MagicStar/PacketAdapters/P2193/P2193SharedPlay.h"
#include "MagicStar/PacketAdapters/P2193/P2193WorldContent.h"
#include "MagicStar/PacketAdapters/P2193/P2193WorldEgress.h"
#include "MagicStar/PacketAdapters/P2225/P2225MovementRequests.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/packet/ClientboundDataDrivenUIShowScreenPacket.h"
#include "mc/network/packet/ClientboundDataStorePacket.h"
#include "mc/network/packet/ClientboundTextureShiftPacket.h"
#include "mc/network/packet/DisconnectPacket.h"
#include "mc/network/packet/NpcDialoguePacket.h"
#include "mc/network/packet/PlayStatusPacket.h"
#include "mc/network/packet/PlayerActionPacket.h"
#include "mc/network/packet/SetLastHurtByPacket.h"
#include "mc/network/packet/ShowStoreOfferPacket.h"
#include "mc/network/packet/StructureTemplateDataResponsePacket.h"

#include <cstdint>
#include <mutex>
#include <string>
#include <utility>

namespace magicstar {
namespace {

bool IsP2193TerminalControl(Packet const& packet) {
    if (packet.getId() == MinecraftPacketIds::Disconnect) {
        auto reason = static_cast<DisconnectPacket const&>(packet).mReason;
        return reason >= Connection::DisconnectFailReason::Unknown &&
               reason <= Connection::DisconnectFailReason::UnsupportedTransport;
    }
    if (packet.getId() == MinecraftPacketIds::PlayStatus) {
        auto status = static_cast<PlayStatusPacket const&>(packet).mStatus;
        return status >= PlayStatus::LoginFailedClientOld &&
               status <= PlayStatus::LoginFailedEditorMismatchVanillaToEditor &&
               status != PlayStatus::PlayerSpawn;
    }
    return false;
}

} // namespace

void MagicStar::SendP2193CommandMetadata(
    NetworkIdentifier const& source, Packet const& packet, SubClientId subId,
    LatestConnectionSelection const& selected, MinecraftPacketIds id, native::PacketSend const& origin
) {
    const auto catalog = [&]() -> P2193CommandCatalog* {
        auto* record = FindLatestLoginRecord(selected, LatestLoginState::Forwarded);
        if (!record || record->protocol != 2193 || !record->p2193_resources.stackConfirmed() ||
            !record->p2193_world.startGameForwarded()) return nullptr;
        return &record->p2193_command_catalog;
    };
    P2193CommandCatalog::Ticket replacement;
    P2193CommandCatalog::Selection update;
    {
        std::scoped_lock lock(mIngressMutex);
        auto* current = catalog();
        if (!current) return;
        if (id == MinecraftPacketIds::AvailableCommands) {
            replacement = current->replace();
        } else {
            update = current->select();
            if (update.expired()) return;
        }
    }
    BinaryStream body;
    packet.write(body);
    std::string target;
    if (!packet_adapters::ConvertP2225ChatCommandNotificationToP2193(
            static_cast<std::uint32_t>(id), body.mBuffer, target) ||
        !IsLatestConnectionCurrent(source, selected)) return;
    packet_adapters::P1001BodyPacket outgoing(packet, std::move(target));
    {
        std::scoped_lock lock(mIngressMutex);
        auto* current = catalog();
        if (!current) return;
        if (replacement ? !current->beginSend(replacement) : !current->matches(update)) return;
    }
    if (!native::SendP2193Current(*this, source, outgoing, subId, selected, origin) || !replacement ||
        !IsLatestConnectionCurrent(source, selected) ||
        !origin.matchesRecipient(*this, source, outgoing, subId, selected)) return;
    std::scoped_lock lock(mIngressMutex);
    if (auto* current = catalog()) current->publish(replacement);
}

void MagicStar::SendP2193DimensionChange(
    NetworkIdentifier const& source, Packet const& packet, SubClientId subId,
    LatestConnectionSelection const& selected, P2193DimensionChange change, native::PacketSend const& origin
) {
    struct DimensionSend {
        MagicStar& plugin;
        LatestConnectionSelection const& selection;
        P2193DimensionTransition::Ticket ticket{};

        ~DimensionSend() {
            if (!ticket) return;
            std::scoped_lock lock(plugin.mIngressMutex);
            if (auto* record = plugin.mIngressConnections.findExact(selection))
                record->p2193_world.dimension().discard(ticket);
        }
    } send{*this, selected};

    {
        std::scoped_lock lock(mIngressMutex);
        auto* record = FindLatestLoginRecord(selected, LatestLoginState::Forwarded);
        if (!record || record->protocol != 2193 || !record->p2193_resources.stackConfirmed() ||
            !record->p2193_world.spawnForwarded()) return;
        send.ticket = record->p2193_world.dimension().stage(change);
    }
    if (!native::SendP2193Current(*this, source, packet, subId, selected, origin) ||
        !IsLatestConnectionCurrent(source, selected) ||
        !origin.matchesRecipient(*this, source, packet, subId, selected)) return;

    std::scoped_lock lock(mIngressMutex);
    auto* record = FindLatestLoginRecord(selected, LatestLoginState::Forwarded);
    if (record && record->p2193_resources.stackConfirmed() && record->p2193_world.spawnForwarded() &&
        record->p2193_world.dimension().publish(send.ticket)) send.ticket.reset();
}

void native::SendP2193Control(
    MagicStar& plugin, NetworkIdentifier const& source, Packet const& packet,
    SubClientId recipientSubId, LatestConnectionSelection const& selected,
    PacketSend const& origin
) {
    try {
        if (plugin.IsLatestConnectionCurrent(source, selected))
            (void)SendP2193Current(plugin, source, packet, recipientSubId, selected, origin);
    } catch (...) {
        plugin.RejectLatestIngressSelection(selected);
    }
}

void native::SendP2193Packet(
    MagicStar& plugin, NetworkIdentifier const& source, Packet const& packet,
    SubClientId recipientSubId, LatestConnectionSelection const& selected,
    MinecraftPacketIds id, PacketSend const& origin,
    native::BroadcastTerrainReuse terrain
) {
    const auto disposition = selected.disposition;
    if (recipientSubId != SubClientId::PrimaryClient ||
        packet.mSenderSubId != SubClientId::PrimaryClient) {
      return;
    }
    auto sendControl = [&] {
      SendP2193Control(plugin, source, packet, recipientSubId, selected, origin);
    };
    if (plugin.isStopping()) {
      if (IsP2193TerminalControl(packet)) sendControl();
      return;
    }
    const auto wire_id = static_cast<std::uint32_t>(id);
    const auto observeOmission = [&] {
      static native::LegacyPacketObservation observation;
      observation.note(plugin.getSelf(), 2193, wire_id, "notification_omitted");
    };
    if (packet_adapters::IsLegacySourceOnlyNotification(wire_id)) {
      if (plugin.IsLatestConnectionCurrent(source, selected)) observeOmission();
      return;
    }
    if (id == MinecraftPacketIds::PlaySound || id == MinecraftPacketIds::StopSound ||
        id == MinecraftPacketIds::ClientboundUpdateSoundData || id == MinecraftPacketIds::RecordStarted) {
      try {
        if (!plugin.P2193PlayNotificationRuntime(selected, id)) return;
        BinaryStream stream;
        packet.write(stream);
        auto sound = packet_adapters::PrepareP2193SoundPacket(wire_id, std::move(stream.mBuffer));
        if (!sound || !plugin.IsLatestConnectionCurrent(source, selected)) return;
        using Decision = P2193SoundDelivery::Decision;
        const auto decision = plugin.QueueP2193Sound(selected, packet, std::move(*sound));
        if (decision == Decision::QueueFull) {
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        if (decision != Decision::Drain) return;
        while (auto outgoing = plugin.NextP2193Sound(selected)) {
          if (!plugin.IsLatestConnectionCurrent(source, selected)) return;
          if (!SendP2193Current(plugin, source, *outgoing, recipientSubId, selected, origin)) return;
        }
      } catch (...) {
        plugin.RejectLatestIngressSelection(selected);
      }
      return;
    }
    const auto notification = packet_adapters::P2193SharedPlayNotificationBody(wire_id);
    using BodyPolicy = packet_adapters::P2193NotificationBody;
    const bool chat_or_command = packet_adapters::IsP2193ChatCommandNotification(wire_id);
    const bool player_control = packet_adapters::IsP2193PlayerControlNotification(wire_id);
    const bool inventory_feedback = packet_adapters::IsP2193InventoryFeedbackPacket(wire_id);
    const bool pack_control = packet_adapters::IsP2193PackControlNotification(wire_id);
    const bool world_content = packet_adapters::IsP2193WorldContentNotification(wire_id);
    const bool dimension_transition = id == MinecraftPacketIds::ChangeDimension || id == MinecraftPacketIds::PlayerAction;
    const bool data_driven_ui = packet_adapters::IsP2193DataDrivenUiNotification(wire_id);
    const bool camera = packet_adapters::IsP2193CameraNotification(wire_id);
    if (notification != BodyPolicy::Unrouted || chat_or_command || player_control ||
        inventory_feedback || dimension_transition || pack_control || world_content || data_driven_ui || camera) {
      try {
        if (id == MinecraftPacketIds::AvailableCommands || id == MinecraftPacketIds::UpdateSoftEnum) {
          plugin.SendP2193CommandMetadata(source, packet, recipientSubId, selected, id, origin);
          return;
        }
        const auto runtime = plugin.P2193PlayNotificationRuntime(selected, id);
        if (!runtime) return;
        if (notification == BodyPolicy::Preserve || data_driven_ui) {
          if (id == MinecraftPacketIds::ShowStoreOffer &&
              static_cast<const ShowStoreOfferPacket&>(packet).mRedirectType >= ShowStoreOfferRedirectType::Count)
            return;
          if (id == MinecraftPacketIds::ClientboundDataStore &&
              static_cast<const ClientboundDataStorePacket&>(packet).mUpdates->size() >
                  packet_adapters::kP2193MaxDataStoreUpdates) return;
          if (id == MinecraftPacketIds::ClientboundDataDrivenUIShowScreen &&
              static_cast<const ClientboundDataDrivenUIShowScreenPacket&>(packet).mScreenId->size() >
                  packet_adapters::kP2193MaxDataDrivenScreenIdBytes) return;
          if (id == MinecraftPacketIds::ClientboundTextureShiftPacket &&
              static_cast<const ClientboundTextureShiftPacket&>(packet).mAction >
                  ClientboundTextureShiftPacketPayload::Action::Sync) return;
          if (id == MinecraftPacketIds::SetLastHurtBy) {
            const ActorType attacker = static_cast<const SetLastHurtByPacket&>(packet).mLastHurtBy;
            if (attacker == ActorType::Frostbite || attacker == ActorType::IceBall) return;
          }
          if (id == MinecraftPacketIds::LocatorBarPacket &&
              !ValidateLegacyLocatorBar(static_cast<const LocatorBarPacket&>(packet))) return;
          if (id == MinecraftPacketIds::StructureTemplateDataExportResponse &&
              static_cast<const StructureTemplateDataResponsePacket&>(packet).mResponseType >
                  StructureTemplateResponseType::Query) return;
          if (id == MinecraftPacketIds::NpcDialoguePacket) {
            using Action = NpcDialoguePacketPayload::NpcDialogueActionType;
            const Action action = static_cast<const NpcDialoguePacket&>(packet).mNpcDialogueActionType;
            if (action != Action::Open && action != Action::Close) return;
          }
          sendControl();
          return;
        }
        BinaryStream body;
        packet.write(body);
        if (chat_or_command) {
          std::string target;
          const auto valid = packet_adapters::ConvertP2225ChatCommandNotificationToP2193(
              wire_id, body.mBuffer, target);
          if (!valid) return;
          body.mBuffer.swap(target);
        } else if (player_control) {
          if (!packet_adapters::ValidateP2193PlayerControlNotification(wire_id, body.mBuffer, *runtime)) return;
        } else if (inventory_feedback) {
          std::string target;
          if (packet_adapters::ConvertP2225InventoryFeedbackToP2193(wire_id, body.mBuffer, target) !=
              packet_adapters::P2193InventoryStatus::Converted) return;
          body.mBuffer.swap(target);
        } else if (pack_control) {
          if (!packet_adapters::ValidateP2193PackControlNotification(wire_id, body.mBuffer)) return;
        } else if (camera) {
          if (!packet_adapters::ValidateP2193CameraNotification(wire_id, body.mBuffer)) {
            if (wire_id == 338) observeOmission();
            return;
          }
        } else if (world_content) {
          if (!packet_adapters::PrepareP2193WorldContentNotification(wire_id, body.mBuffer)) return;
        } else if (notification == BodyPolicy::ProjectLevelSound) {
          if (!packet_adapters::PrepareP2193LevelSoundNotification(body.mBuffer)) return;
        } else if (id == MinecraftPacketIds::ChangeDimension) {
          const auto change = ReadP2193DimensionChange(body.mBuffer);
          if (!change) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          if (plugin.P2193PlayNotificationRuntime(selected, id) != runtime ||
              !plugin.IsLatestConnectionCurrent(source, selected)) return;
          packet_adapters::P1001BodyPacket validated(packet, std::move(body.mBuffer));
          plugin.SendP2193DimensionChange(source, validated, recipientSubId, selected, *change, origin);
          return;
        } else if (id == MinecraftPacketIds::PlayerAction) {
          const auto action = packet_adapters::ReadP2225PlayerActionBody(body.mBuffer);
          if (!action || action->runtime_id != *runtime ||
              action->action != static_cast<std::int32_t>(PlayerActionType::ChangeDimensionAck)) return;
        } else if (!packet_adapters::ValidateP2193SharedPlayNotification(wire_id, body.mBuffer)) {
          if (wire_id == 137 || wire_id == 190) observeOmission();
          return;
        }
        if (plugin.P2193PlayNotificationRuntime(selected, id) == runtime &&
            plugin.IsLatestConnectionCurrent(source, selected)) {
          packet_adapters::P1001BodyPacket validated(packet, std::move(body.mBuffer));
          if (!SendP2193Current(plugin, source, validated, recipientSubId, selected, origin)) return;
        }
      } catch (...) {
        plugin.RejectLatestIngressSelection(selected);
      }
      return;
    }
    using Send = packet_adapters::P2193ServerSend;
    Send send;
    switch (id) {
      case MinecraftPacketIds::Ping:
      case MinecraftPacketIds::SendPartyDestinationCookie:
        if (disposition == LatestStartGameDisposition::Joining) sendControl();
        return;
      case MinecraftPacketIds::ClientCacheMissResponsePacket:
        return; // The current route delivers only uncached chunks.
      case MinecraftPacketIds::PlayerVideoCapturePacket:
        return; // The pinned retail runtimes omit development capture.
      case MinecraftPacketIds::CraftingData:
      case MinecraftPacketIds::UnlockedRecipes:
        if (disposition != LatestStartGameDisposition::Reject)
          plugin.SendP2193Recipes(source, packet, recipientSubId, selected, origin);
        return;
      case MinecraftPacketIds::Disconnect:
        if (IsP2193TerminalControl(packet)) sendControl();
        return;
      case MinecraftPacketIds::PlayStatus: {
        auto status = static_cast<PlayStatusPacket const&>(packet).mStatus;
        if (status == PlayStatus::PlayerSpawn) {
          plugin.SendP2193WorldPacket(source, packet, recipientSubId, selected,
              packet_adapters::DescribeP2193WorldPacket(wire_id), terrain, origin);
          return;
        }
        if (status != PlayStatus::LoginSuccess) {
          if (IsP2193TerminalControl(packet)) sendControl();
          return;
        }
        send = Send::LoginSuccess;
        break;
      }
      case MinecraftPacketIds::ServerToClientHandshake: send = Send::Challenge; break;
      case MinecraftPacketIds::ResourcePacksInfo: send = Send::Info; break;
      case MinecraftPacketIds::ResourcePackStack: send = Send::Stack; break;
      case MinecraftPacketIds::ResourcePackDataInfo: send = Send::DataInfo; break;
      case MinecraftPacketIds::ResourcePackChunkData: send = Send::Chunk; break;
      case MinecraftPacketIds::LeviLaminaRuntimePacket:
        try {
          if (plugin.CanOmitP2193Registration(selected)) {
            BinaryStream body;
            packet.write(body);
            if (packet_adapters::InspectP2168RuntimeRegistration(body.mBuffer) ==
                    packet_adapters::P2168OptionalBootstrapStatus::kOmitted &&
                plugin.CanOmitP2193Registration(selected)) return;
          }
        } catch (...) {}
        plugin.rejectLatestStartGame(source, recipientSubId, selected);
        return;
      default: {
        const auto route = packet_adapters::DescribeP2193WorldPacket(wire_id);
        if (route.payload != packet_adapters::P2193WorldPayload::Unrouted)
          plugin.SendP2193WorldPacket(source, packet, recipientSubId, selected, route, terrain, origin);
        return;
      }
    }
    try {
      BinaryStream body;
      const bool resource = send != Send::Challenge && send != Send::LoginSuccess;
      if (resource) packet.write(body);
      if (disposition == LatestStartGameDisposition::Joining &&
          plugin.AcceptP2193ServerSend(selected, send, body.mBuffer) &&
          plugin.IsLatestConnectionCurrent(source, selected)) {
        if (resource) {
          packet_adapters::P1001BodyPacket validated(packet, std::move(body.mBuffer));
          if (!SendP2193Current(plugin, source, validated, recipientSubId, selected, origin)) return;
        } else {
          if (!SendP2193Current(plugin, source, packet, recipientSubId, selected, origin)) return;
        }
        if ((send == Send::LoginSuccess || send == Send::Info || send == Send::Stack) &&
            plugin.IsLatestConnectionCurrent(source, selected))
          plugin.getSelf().getLogger().info("MagicStar p2193_resource stage=sent sequence={} packet_id={}",
                                           selected.sequence, static_cast<int>(id));
        return;
      }
    } catch (...) {
    }
    plugin.rejectLatestStartGame(source, recipientSubId, selected);
    return;
}

} // namespace magicstar
#endif
