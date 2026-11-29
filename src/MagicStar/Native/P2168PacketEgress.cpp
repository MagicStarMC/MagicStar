#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/LegacyPacketObservation.h"
#include "MagicStar/PacketAdapters/Common/LegacyOptionalPackets.h"
#include "MagicStar/Native/BroadcastTerrainSource.h"
#include "MagicStar/Native/LegacyLocatorBar.h"
#include "MagicStar/Native/MixedBlockSubmission.h"
#include "MagicStar/Native/PacketEgress.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/PacketAdapters/Common/InventoryFeedbackObservation.h"
#include "MagicStar/PacketAdapters/P1001/P1001BodyPacket.h"
#include "MagicStar/PacketAdapters/P2225/P2225ActorData.h"
#include "MagicStar/PacketAdapters/P2225/P2225AddActor.h"
#include "MagicStar/PacketAdapters/P2225/P2225AddItemActor.h"
#include "MagicStar/PacketAdapters/P2225/P2225Animate.h"
#include "MagicStar/PacketAdapters/P2225/P2225CameraPresets.h"
#include "MagicStar/PacketAdapters/P2225/P2225PlayerList.h"
#include "MagicStar/PacketAdapters/P2225/P2225PlayerMovement.h"
#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/PacketAdapters/P2168/P2168Actor.h"
#include "MagicStar/PacketAdapters/P2168/P2168AttributeLayer.h"
#include "MagicStar/PacketAdapters/P2168/P2168AvailableCommands.h"
#include "MagicStar/PacketAdapters/P2168/P2168BlockActorData.h"
#include "MagicStar/PacketAdapters/P2168/P2168BossEvent.h"
#include "MagicStar/PacketAdapters/P2168/P2168CreativeContent.h"
#include "MagicStar/PacketAdapters/P2168/P2168InventoryEgress.h"
#include "MagicStar/PacketAdapters/P2168/P2168LegacyTelemetry.h"
#include "MagicStar/PacketAdapters/P2168/P2168LevelEvent.h"
#include "MagicStar/PacketAdapters/P2168/P2168Map.h"
#include "MagicStar/PacketAdapters/P2168/P2168NativeBootstrap.h"
#include "MagicStar/PacketAdapters/P2168/P2168OptionalBootstrap.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerSkin.h"
#include "MagicStar/PacketAdapters/P2168/P2168PositionTracking.h"
#include "MagicStar/PacketAdapters/P2168/P2168PrimitiveShapes.h"
#include "MagicStar/PacketAdapters/P2168/P2168ResourcePacks.h"
#include "MagicStar/PacketAdapters/P2168/P2168Sound.h"
#include "MagicStar/PacketAdapters/P2168/P2168TerrainEgress.h"
#include "MagicStar/PacketAdapters/P2168/P2168UpdateEquip.h"
#include "MagicStar/PacketAdapters/P2168/P2168UpdateTrade.h"
#include "MagicStar/PacketAdapters/P975/P975Gameplay.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/packet/ActorEventPacket.h"
#include "mc/network/packet/AddActorPacket.h"
#include "mc/network/packet/AgentAnimationPacket.h"
#include "mc/network/packet/ClientboundControlSchemeSetPacket.h"
#include "mc/network/packet/ClientboundDataDrivenUIShowScreenPacket.h"
#include "mc/network/packet/ClientboundDataStorePacket.h"
#include "mc/network/packet/ClientboundTextureShiftPacket.h"
#include "mc/network/packet/CommandOutputPacket.h"
#include "mc/network/packet/CompletedUsingItemPacket.h"
#include "mc/network/packet/ContainerClosePacket.h"
#include "mc/network/packet/ContainerOpenPacket.h"
#include "mc/network/packet/ContainerRegistryCleanupPacket.h"
#include "mc/network/packet/MovementEffectPacket.h"
#include "mc/network/packet/PlayerActionPacket.h"
#include "mc/network/packet/PlayerLocationPacket.h"
#include "mc/network/packet/RemoveActorPacket.h"
#include "mc/network/packet/SetActorDataPacket.h"
#include "mc/network/packet/SetDefaultGameTypePacket.h"
#include "mc/network/packet/SetLastHurtByPacket.h"
#include "mc/network/packet/ShowStoreOfferPacket.h"
#include "mc/network/packet/StructureTemplateDataResponsePacket.h"
#include "mc/world/actor/DataItem.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace magicstar {

void native::SendP2168Packet(
    MagicStar& plugin, NetworkIdentifier const& source, Packet const& packet,
    SubClientId recipientSubId, LatestConnectionSelection const& selected,
    MinecraftPacketIds id, PacketSend const& origin,
    native::BroadcastTerrainReuse terrain
) {
    const auto disposition = selected.disposition;
    std::optional<packet_adapters::P1001BodyPacket> converted;
    bool omitted = false;
    MinecartIdentities::Identity minecartUpdate;
    const bool primary = recipientSubId == SubClientId::PrimaryClient &&
                         packet.mSenderSubId == SubClientId::PrimaryClient;
    const auto wireId = static_cast<std::uint32_t>(id);
    const auto observeOmission = [&] {
      static native::LegacyPacketObservation observation;
      observation.note(plugin.getSelf(), 2168, wireId, "notification_omitted");
    };
    const auto skipUnadapted = [&] {
      return recipientSubId == SubClientId::PrimaryClient &&
             packet.mSenderSubId == SubClientId::PrimaryClient &&
             plugin.SkipP2168UnadaptedEgress(selected, id);
    };
    if (id == MinecraftPacketIds::ClientCacheMissResponsePacket) {
      // Blob responses cannot contribute to the negotiated uncached terrain.
      return;
    }
    if (id == MinecraftPacketIds::PlayerVideoCapturePacket) {
      // The pinned retail runtimes do not implement development capture.
      return;
    }
    if (packet_adapters::IsLegacySourceOnlyNotification(wireId)) {
      if (primary && plugin.IsLatestConnectionCurrent(source, selected)) observeOmission();
      return;
    }
    if (id == MinecraftPacketIds::StartGame) {
      plugin.SendP2168StartGame(source, packet, recipientSubId, selected, origin);
      return;
    }
    try {
      if (id == MinecraftPacketIds::EditorNetworkPacket) {
        if (!primary || !plugin.CanSendP2168EditorNetwork(selected)) return;
        BinaryStream stream;
        packet.write(stream);
        if (!packet_adapters::ValidateLegacyEditorNetwork(stream.mBuffer)) {
          observeOmission();
          return;
        }
        if (plugin.CanSendP2168EditorNetwork(selected) && plugin.IsLatestConnectionCurrent(source, selected)) {
          packet_adapters::P1001BodyPacket validated(packet, std::move(stream.mBuffer));
          origin(source, validated, recipientSubId);
        }
        return;
      }
      if (id == MinecraftPacketIds::ContainerOpen ||
          id == MinecraftPacketIds::ContainerClose) {
        if (disposition != LatestStartGameDisposition::Convert ||
            static_cast<unsigned>(recipientSubId) != 0 ||
            static_cast<unsigned>(packet.mSenderSubId) != 0) {
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        const auto type = id == MinecraftPacketIds::ContainerOpen
                              ? static_cast<const ContainerOpenPacket&>(packet)
                                    .mType
                              : static_cast<const ContainerClosePacket&>(packet)
                                    .mContainerType;
        if (!packet_adapters::IsP2168ContainerType(
                static_cast<std::int8_t>(type)) ||
            !plugin.IsLatestConnectionCurrent(source, selected)) {
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        origin(source, packet, recipientSubId);
        return;
      }
      if (packet_adapters::IsP2168NativeBootstrapPacket(
              static_cast<std::uint32_t>(id))) {
        if (id == MinecraftPacketIds::ActorEvent) {
          const auto& event = static_cast<const ActorEventPacket&>(packet);
          using EventDisposition = packet_adapters::P2168ActorEventDisposition;
          // Dropped item merges carry the new unsigned byte count directly.
          const bool stackSizeUpdate =
              event.mEventId == ActorEvent::UpdateStackSize &&
              std::in_range<std::uint8_t>(event.mData);
          const auto eventDisposition = stackSizeUpdate
              ? EventDisposition::Forward
              : packet_adapters::ClassifyP2168ActorEvent(
                    static_cast<std::uint8_t>(event.mEventId), event.mData,
                    selected.item_binding.get());
          if (eventDisposition != EventDisposition::Forward) {
            if (primary && plugin.IsLatestConnectionCurrent(source, selected)) observeOmission();
            return;
          }
        }
        if (disposition != LatestStartGameDisposition::Convert ||
            static_cast<unsigned>(recipientSubId) != 0 ||
            static_cast<unsigned>(packet.mSenderSubId) != 0 ||
            !plugin.IsLatestConnectionCurrent(source, selected)) {
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        if (id == MinecraftPacketIds::PlayerAction &&
            static_cast<const PlayerActionPacket&>(packet).mAction !=
                PlayerActionType::ChangeDimensionAck) {
          return;
        }
        if (id == MinecraftPacketIds::MobEffect) {
          BinaryStream body;
          packet.write(body);
          if (!packet_adapters::ValidateP975NativeGameplayBody(28, body.mBuffer)) return;
        }
        if (id == MinecraftPacketIds::SetLastHurtBy) {
          const auto& hurt = static_cast<const SetLastHurtByPacket&>(packet);
          // These are the only native ActorType additions after 2168.
          // Omit the notification instead of naming a different attacker.
          if (hurt.mLastHurtBy == ActorType::Frostbite ||
              hurt.mLastHurtBy == ActorType::IceBall) {
            return;
          }
        }
        if (id == MinecraftPacketIds::SetDefaultGameType) {
          const auto type = static_cast<const SetDefaultGameTypePacket&>(packet)
                                .mDefaultGameType;
          if (type == GameType::Undefined) return;
          if (!packet_adapters::IsP2168DefaultGameType(
                  static_cast<std::int32_t>(type))) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
        }
        if (id == MinecraftPacketIds::CommandOutput) {
          const auto& output = static_cast<const CommandOutputPacket&>(packet);
          if (!packet_adapters::IsP2168CommandOutput(
                  static_cast<std::uint8_t>(output.mOriginData->mType),
                  static_cast<std::int32_t>(output.mOutput->mType))) {
            // Preserve origin identity: an unsupported notification cannot be
            // re-labelled as output from this player.
            return;
          }
        }
        if (id == MinecraftPacketIds::CompletedUsingItem) {
          const auto& use = static_cast<const CompletedUsingItemPacket&>(packet);
          if (!selected.item_binding ||
              !packet_adapters::IsP2168CompletedItemUse(
                  use.mItemId, use.mItemUseMethod, *selected.item_binding)) {
            observeOmission();
            return;
          }
        }
        if (id == MinecraftPacketIds::ContainerRegistryCleanup) {
          const auto& cleanup =
              static_cast<const ContainerRegistryCleanupPacket&>(packet);
          for (const auto& container : *cleanup.mRemovedContainers) {
            if (static_cast<unsigned>(container.mName) > 66) {
              plugin.rejectLatestStartGame(source, recipientSubId, selected);
              return;
            }
          }
        }
        if (id == MinecraftPacketIds::MovementEffect) {
          const auto effect = static_cast<const MovementEffectPacket&>(packet).mEffectType;
          if (effect < MovementEffectType::GlideBoost || effect > MovementEffectType::GeyserBoost) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
        }
        if (id == MinecraftPacketIds::ClientboundControlSchemeSetPacket &&
            static_cast<const ClientboundControlSchemeSetPacket&>(packet).mControlScheme >
                ControlScheme::Scheme::PlayerRelativeStrafe) {
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        if ((id == MinecraftPacketIds::ShowStoreOffer &&
             static_cast<const ShowStoreOfferPacket&>(packet).mRedirectType >= ShowStoreOfferRedirectType::Count) ||
            (id == MinecraftPacketIds::AgentAnimation &&
             static_cast<const AgentAnimationPacket&>(packet).mAnim > AgentAnimation::Shrug)) {
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        if (id == MinecraftPacketIds::StructureTemplateDataExportResponse &&
            static_cast<const StructureTemplateDataResponsePacket&>(packet).mResponseType >
                StructureTemplateResponseType::Query) {
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        if (id == MinecraftPacketIds::ClientboundDataStore) {
          constexpr std::size_t kMaxUpdates = 500;
          const auto& updates = *static_cast<const ClientboundDataStorePacket&>(packet).mUpdates;
          if (updates.size() > kMaxUpdates) return;
        }
        if (id == MinecraftPacketIds::ClientboundDataDrivenUIShowScreen) {
          constexpr std::size_t kMaxScreenIdBytes = 500;
          const auto& screen_id = *static_cast<const ClientboundDataDrivenUIShowScreenPacket&>(packet).mScreenId;
          if (screen_id.size() > kMaxScreenIdBytes) return;
        }
        if (id == MinecraftPacketIds::ClientboundTextureShiftPacket &&
            static_cast<const ClientboundTextureShiftPacket&>(packet).mAction >
                ClientboundTextureShiftPacketPayload::Action::Sync) {
          return;
        }
        if (id == MinecraftPacketIds::PlayerLocation) {
          using Location = PlayerLocationPacketPayload;
          const auto& location = *static_cast<const PlayerLocationPacket&>(packet).mLocation;
          // Both native readers check the inner type against the wire variant.
          if (const auto* coordinates = std::get_if<Location::CoordinatesLocation>(&location)) {
            if (coordinates->mType != Location::Type::Coordinates) return;
          } else {
            const auto* hidden = std::get_if<Location::HiddenLocation>(&location);
            if (!hidden || hidden->mType != Location::Type::Hide) return;
          }
        }
        if (id == MinecraftPacketIds::LocatorBarPacket) {
          if (!native::ValidateLegacyLocatorBar(static_cast<const LocatorBarPacket&>(packet))) return;
          if (!plugin.IsLatestConnectionCurrent(source, selected)) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
        }
        if (id == MinecraftPacketIds::RemoveActor) {
          const auto& removal = static_cast<const RemoveActorPacket&>(packet);
          plugin.RemoveP2168Minecart(selected, removal.mEntityId.get().rawID);
        } else if (id == MinecraftPacketIds::ChangeDimension) {
          plugin.ClearP2168Minecarts(selected);
        }
        origin(source, packet, recipientSubId);
        return;
      }
      if (id == MinecraftPacketIds::SetPlayerFurnaceOptions) {
        if (disposition != LatestStartGameDisposition::Convert ||
            static_cast<unsigned>(recipientSubId) != 0 ||
            static_cast<unsigned>(packet.mSenderSubId) != 0 ||
            !plugin.IsLatestConnectionCurrent(source, selected)) {
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        BinaryStream stream;
        packet.write(stream);
        if (packet_adapters::InspectP2168FurnaceOptions(stream.mBuffer) !=
                packet_adapters::P2168OptionalBootstrapStatus::kOmitted ||
            !plugin.IsLatestConnectionCurrent(source, selected)) {
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
        }
        return;
      }
      if (id == MinecraftPacketIds::LeviLaminaRuntimePacket) {
        if (static_cast<unsigned>(recipientSubId) != 0 ||
            static_cast<unsigned>(packet.mSenderSubId) != 0 ||
            !plugin.IsP2168BootstrapAnnouncementCurrent(source, selected)) {
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        BinaryStream stream;
        packet.write(stream);
        if (packet_adapters::InspectP2168RuntimeRegistration(
                stream.mBuffer) !=
                packet_adapters::P2168OptionalBootstrapStatus::kOmitted ||
            !plugin.IsP2168BootstrapAnnouncementCurrent(source, selected)) {
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
        }
        return;
      }
    } catch (...) {
      plugin.rejectLatestStartGame(source, recipientSubId, selected);
      return;
    }
    if (id == MinecraftPacketIds::ItemRegistryPacket) {
      plugin.SendP2168ItemRegistry(source, packet, recipientSubId, selected, origin);
      return;
    }
    if (id == MinecraftPacketIds::CraftingData || id == MinecraftPacketIds::UnlockedRecipes) {
      plugin.SendP2168Recipes(source, packet, recipientSubId, selected, origin);
      return;
    }
    try {
      std::optional<packet_adapters::InventoryResponseObservation> inventoryResponses;
      if (disposition == LatestStartGameDisposition::Convert) {
        std::optional<BinaryStream> stream;
        const auto nativeBody = [&]() -> std::string& {
          if (!stream) {
            stream.emplace();
            packet.write(*stream);
          }
          return stream->mBuffer;
        };
        std::string target;
        std::shared_ptr<const std::string> sharedTerrainBody;
        bool success = false;
        switch (id) {
          case MinecraftPacketIds::PrimitiveShapesPacket:
            success = recipientSubId == SubClientId::PrimaryClient &&
                      packet.mSenderSubId == SubClientId::PrimaryClient &&
                      packet_adapters::ConvertP2225PrimitiveShapesToP2168(
                          nativeBody(), target);
            break;
          case MinecraftPacketIds::ClientboundAttributeLayerSyncPacket: {
            if (recipientSubId != SubClientId::PrimaryClient ||
                packet.mSenderSubId != SubClientId::PrimaryClient) {
              break;
            }
            using Status = packet_adapters::P2168AttributeLayerStatus;
            const auto status = packet_adapters::ConvertP2225AttributeLayerToP2168(
                nativeBody(), target);
            success = status == Status::kConverted ||
                      status == Status::kConvertedWithOmissions;
            omitted = status == Status::kOmitted;
            break;
          }
          case MinecraftPacketIds::BossEvent: {
            if (recipientSubId != SubClientId::PrimaryClient ||
                packet.mSenderSubId != SubClientId::PrimaryClient) {
              break;
            }
            const auto status = packet_adapters::ConvertP2225BossEventToP2168(
                nativeBody(), target);
            success = status == packet_adapters::P2168BossEventStatus::kConverted;
            omitted = status == packet_adapters::P2168BossEventStatus::kOmittedRequest;
            break;
          }
          case MinecraftPacketIds::LegacyTelemetryEvent: {
            if (recipientSubId != SubClientId::PrimaryClient ||
                packet.mSenderSubId != SubClientId::PrimaryClient) return;
            const auto status = packet_adapters::ConvertP2225LegacyTelemetryToP2168(
                nativeBody(), selected.item_binding.get(), target);
            success = status == packet_adapters::P2168TelemetryStatus::Converted;
            // BDS has already applied the kill. Only the optional client
            // telemetry notification depends on this projection.
            if (!success) {
              plugin.ObserveP2168Telemetry(selected, status);
              return;
            }
            break;
          }
          case MinecraftPacketIds::UpdateEquip:
            success = recipientSubId == SubClientId::PrimaryClient &&
                      packet.mSenderSubId == SubClientId::PrimaryClient &&
                      selected.item_binding &&
                      packet_adapters::ValidateP2168UpdateEquip(nativeBody());
            if (success) target = nativeBody();
            break;
          case MinecraftPacketIds::LevelEvent: {
            if (static_cast<unsigned>(recipientSubId) != 0 ||
                static_cast<unsigned>(packet.mSenderSubId) != 0) {
              break;
            }
            using Status = packet_adapters::LegacyLevelEventStatus;
            const auto event_status = packet_adapters::ConvertP2225LevelEventToP2168(nativeBody(), target);
            success = event_status == Status::kValidated;
            // A valid presentation effect may have no verified 2168 mapping.
            omitted = event_status == Status::kOmitted || event_status == Status::kUnsupported;
            if (!success && event_status != Status::kOmitted) {
              plugin.ObserveP2168FilteredLevelEvent(selected, event_status, nativeBody());
            }
            break;
          }
          case MinecraftPacketIds::LevelEventGeneric:
            if (recipientSubId == SubClientId::PrimaryClient && packet.mSenderSubId == SubClientId::PrimaryClient) {
              using Status = packet_adapters::LegacyLevelEventStatus;
              const auto status = packet_adapters::InspectP2225LegacyLevelEventGeneric(nativeBody());
              success = status == Status::kValidated;
              omitted = status == Status::kUnsupported;
              if (success) target = nativeBody();
            }
            break;
          case MinecraftPacketIds::CameraSpline: {
            using Status = packet_adapters::P2168OptionalBootstrapStatus;
            if (primary) {
              const auto status = packet_adapters::InspectP2168EmptyCameraSpline(nativeBody());
              success = status == Status::kValidated;
              if (status == Status::kUnsupported) {
                if (plugin.IsLatestConnectionCurrent(source, selected)) observeOmission();
                return;
              }
              if (success) target = nativeBody();
            }
            break;
          }
          case MinecraftPacketIds::AvailableCommands:
            success =
                packet_adapters::ConvertP2225AvailableCommandsToP2168(
                    nativeBody(), target) ==
                packet_adapters::AvailableCommandsConversionStatus::Converted;
            break;
          case MinecraftPacketIds::ResourcePacksInfo:
            success =
                packet_adapters::ConvertP2225ResourcePacksInfoToP2168(
                    nativeBody(), target) ==
                packet_adapters::ResourcePackConversionStatus::Converted;
            break;
          case MinecraftPacketIds::ResourcePackStack:
            success =
                packet_adapters::ConvertP2225ResourcePackStackToP2168(
                    nativeBody(), target) ==
                packet_adapters::ResourcePackConversionStatus::Converted;
            break;
          case MinecraftPacketIds::ResourcePackDataInfo:
            success =
                packet_adapters::ConvertP2225ResourcePackDataInfoToP2168(
                    nativeBody(), target) ==
                packet_adapters::ResourcePackConversionStatus::Converted;
            break;
          case MinecraftPacketIds::ResourcePackChunkData:
            success =
                packet_adapters::ConvertP2225ResourcePackChunkDataToP2168(
                    nativeBody(), target) ==
                packet_adapters::ResourcePackConversionStatus::Converted;
            break;
          case MinecraftPacketIds::PlayerList:
            success = packet_adapters::ConvertP2225PlayerListToP2168(
                          nativeBody(), target) ==
                      packet_adapters::PlayerListConversionStatus::Converted;
            break;
          case MinecraftPacketIds::PlayerSkin:
            success = static_cast<unsigned>(recipientSubId) == 0 &&
                      static_cast<unsigned>(packet.mSenderSubId) == 0 &&
                      packet_adapters::ConvertP2225PlayerSkinToP2168(
                          nativeBody(), target) ==
                          packet_adapters::P2168PlayerSkinStatus::kConverted;
            break;
          case MinecraftPacketIds::BlockActorData:
            success = static_cast<unsigned>(recipientSubId) == 0 &&
                      static_cast<unsigned>(packet.mSenderSubId) == 0 &&
                      packet_adapters::ValidateP2168BlockActorData(nativeBody());
            if (success) target = nativeBody();
            break;
          case MinecraftPacketIds::PositionTrackingDBServerBroadcast:
            success =
                recipientSubId == SubClientId::PrimaryClient &&
                packet.mSenderSubId == SubClientId::PrimaryClient &&
                packet_adapters::ValidateP2168PositionTrackingBroadcast(
                    nativeBody());
            if (success) target = nativeBody();
            break;
          case MinecraftPacketIds::UpdateTrade:
            success =
                recipientSubId == SubClientId::PrimaryClient &&
                packet.mSenderSubId == SubClientId::PrimaryClient &&
                selected.item_binding &&
                packet_adapters::ConvertP2225UpdateTradeToP2168(
                    nativeBody(), *selected.item_binding, target) ==
                    packet_adapters::P2168UpdateTradeStatus::kConverted;
            break;
          case MinecraftPacketIds::LevelSoundEvent:
          case MinecraftPacketIds::PlaySound:
          case MinecraftPacketIds::ClientboundUpdateSoundData:
          case MinecraftPacketIds::RecordStarted: {
            if (id == MinecraftPacketIds::LevelSoundEvent &&
                (recipientSubId != SubClientId::PrimaryClient ||
                 packet.mSenderSubId != SubClientId::PrimaryClient)) {
              break;
            }
            const auto sound_status = packet_adapters::PrepareP2168SoundEgress(
                static_cast<std::uint32_t>(id), nativeBody(), target);
            success = sound_status == packet_adapters::P2168SoundEgressStatus::Converted;
            omitted = sound_status == packet_adapters::P2168SoundEgressStatus::Omitted;
            break;
          }
          case MinecraftPacketIds::MapData: {
            if (recipientSubId != SubClientId::PrimaryClient ||
                packet.mSenderSubId != SubClientId::PrimaryClient) {
              break;
            }
            const auto status = packet_adapters::ConvertP2225MapToP2168(
                nativeBody(), target);
            success = status == packet_adapters::P2168MapStatus::kConverted ||
                      status == packet_adapters::P2168MapStatus::kProjectedMarkers;
            break;
          }
          case MinecraftPacketIds::PlayerEquipment:
            success = selected.item_binding &&
                      packet_adapters::P2225MobEquipmentToP2168(
                          nativeBody(), target, *selected.item_binding) ==
                          packet_adapters::P2168InventoryStatus::Converted;
            break;
          case MinecraftPacketIds::MobArmorEquipment:
            success = selected.item_binding &&
                      packet_adapters::P2225MobArmourEquipmentToP2168(
                          nativeBody(), target, *selected.item_binding) ==
                          packet_adapters::P2168InventoryStatus::Converted;
            break;
          case MinecraftPacketIds::InventoryContent:
          case MinecraftPacketIds::InventoryTransaction:
          case MinecraftPacketIds::InventorySlot: {
            if (recipientSubId != SubClientId::PrimaryClient ||
                packet.mSenderSubId != SubClientId::PrimaryClient) return;
            const auto delivery = plugin.PrepareP2168InventoryPacket(
                source, packet, selected, static_cast<std::uint32_t>(id), std::move(nativeBody()), target);
            if (delivery == P2168InventoryDelivery::kDeferred) return;
            success = delivery == P2168InventoryDelivery::kImmediate;
            break;
          }
          case MinecraftPacketIds::ItemStackResponse:
            if (recipientSubId != SubClientId::PrimaryClient ||
                packet.mSenderSubId != SubClientId::PrimaryClient) return;
            success = selected.item_binding &&
                      packet_adapters::P2225ItemStackResponseToP2168(
                          nativeBody(), target) ==
                          packet_adapters::P2168InventoryStatus::Converted;
            if (success && plugin.InventoryObservationEnabled())
              inventoryResponses = packet_adapters::ReadInventoryResponseObservation(nativeBody());
            break;
          case MinecraftPacketIds::CreativeContent:
            success = selected.item_binding &&
                      packet_adapters::ConvertP2225CreativeContentToP2168(
                          nativeBody(), *selected.item_binding, target) ==
                          packet_adapters::P2225InventoryConversionStatus::
                              Converted;
            break;
          case MinecraftPacketIds::AddPlayer:
            success = selected.item_binding &&
                      packet_adapters::ConvertP2225AddPlayerToP2168(
                          nativeBody(), target, *selected.item_binding) ==
                          packet_adapters::P2225ActorDataConversionStatus::
                              Converted;
            break;
          case MinecraftPacketIds::AddActor:
            success =
                packet_adapters::ConvertP2225AddActorToP2168(nativeBody(),
                                                             target) ==
                packet_adapters::P2225ActorDataConversionStatus::Converted;
            break;
          case MinecraftPacketIds::AddItemActor:
            success = selected.item_binding &&
                      packet_adapters::ConvertP2225AddItemActorToP2168(
                          nativeBody(), target, *selected.item_binding) ==
                          packet_adapters::P2225ActorDataConversionStatus::
                              Converted;
            break;
          case MinecraftPacketIds::SetActorData: {
            const auto& update = static_cast<const SetActorDataPacket&>(packet);
            if (primary && std::ranges::any_of(*update.mPackedItems, [](const auto& item) {
                  return item && item->getId() == static_cast<DataItem::ID>(ActorDataIDs::DisplayTileRuntimeId) &&
                         item->getType() == DataItemType::Int;
                })) {
              minecartUpdate = plugin.CaptureP2168Minecart(selected, update.mId.get().rawID);
            }
            success = packet_adapters::ConvertP2225ActorDataToP2168(
                          nativeBody(), target, minecartUpdate ? &minecartUpdate->display : nullptr) ==
                      packet_adapters::P2225ActorDataConversionStatus::Converted;
            break;
          }
          case MinecraftPacketIds::Animate:
            success = packet_adapters::ConvertP2225AnimateToP2168(
                          nativeBody(), target) ==
                      packet_adapters::AnimateConversionStatus::Converted;
            break;
          case MinecraftPacketIds::UpdateAbilitiesPacket:
            success =
                packet_adapters::ConvertP2225UpdateAbilitiesToP2168(
                    nativeBody(), target) ==
                packet_adapters::P2225ActorDataConversionStatus::Converted;
            break;
          case MinecraftPacketIds::FullChunkData:
          case MinecraftPacketIds::SubChunkPacket:
          case MinecraftPacketIds::UpdateBlock:
          case MinecraftPacketIds::UpdateBlockSynced:
          case MinecraftPacketIds::UpdateSubChunkBlocks: {
            sharedTerrainBody = terrain.CachedProjection();
            if (sharedTerrainBody) {
              success = true;
              break;
            }
            success = terrain.ProjectSource(nativeBody, [&](std::string_view body) {
              return packet_adapters::PrepareP2168TerrainEgress(
                  static_cast<std::uint32_t>(id), body, target);
            });
            if (success) sharedTerrainBody = terrain.ShareProjection(target);
            break;
          }
          case MinecraftPacketIds::DimensionDataPacket:
            success = packet_adapters::PrepareP2168TerrainEgress(
                static_cast<std::uint32_t>(id), nativeBody(), target);
            break;
          case MinecraftPacketIds::MovePlayer:
            success =
                packet_adapters::ConvertP2225MovePlayerToP2168(nativeBody(),
                                                               target) ==
                packet_adapters::PlayerMovementConversionStatus::Converted;
            break;
          case MinecraftPacketIds::MoveDeltaActor:
            success =
                packet_adapters::ConvertP2225MoveActorDeltaToP2168(
                    nativeBody(), target) ==
                packet_adapters::PlayerMovementConversionStatus::Converted;
            break;
          case MinecraftPacketIds::CameraPresets: {
            // Native target-10 fixtures establish the shared 2168/1001
            // camera format.
            const auto status = packet_adapters::convertP2225CameraPresetsToP1001(nativeBody(), target);
            if (status == packet_adapters::CameraPresetsStatus::Unsupported && skipUnadapted()) return;
            success = status == packet_adapters::CameraPresetsStatus::Converted;
            break;
          }
          default:
            if (skipUnadapted()) return;
            break;
        }
        if (omitted) {
          if (!plugin.IsLatestConnectionCurrent(source, selected)) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
          }
          return;
        }
        if (success) {
          if (sharedTerrainBody) converted.emplace(std::move(sharedTerrainBody), packet);
          else converted.emplace(packet, std::move(target));
        }
      }
      if (converted && !plugin.IsLatestConnectionCurrent(source, selected)) {
        converted.reset();
      }
      if (!converted) {
        plugin.getSelf().getLogger().warn("MagicStar p2168_join stage=outbound_rejected sequence={} packet_id={}",
                                          selected.sequence, static_cast<int>(id));
        plugin.rejectLatestStartGame(source, recipientSubId, selected);
        return;
      }
      if (id == MinecraftPacketIds::AddActor && primary) {
        const auto& spawn = static_cast<const AddActorPacket&>(packet);
        if (!plugin.PublishP2168ActorIdentity(selected, spawn.mEntityId.get().rawID,
                                              spawn.mRuntimeId.get().rawID, spawn.mActorType.get())) return;
      }
      if (minecartUpdate && !plugin.IsP2168MinecartCurrent(selected, minecartUpdate)) return;
      origin(source, *converted, recipientSubId);
      if (auto* submission = terrain.BlockSubmission(); submission &&
          converted->getId() == MinecraftPacketIds::UpdateBlock && converted->mSenderSubId == SubClientId::PrimaryClient) {
        submission->submitted2168(selected.sequence, converted->body());
      }
      if (inventoryResponses) plugin.ObserveInventoryResponses(selected, *inventoryResponses);
      plugin.ObserveInventoryUpdate(selected, id, converted->body());
      if (id == MinecraftPacketIds::LegacyTelemetryEvent) {
        plugin.ObserveP2168Telemetry(selected, packet_adapters::P2168TelemetryStatus::Converted);
      }
    } catch (...) {
      plugin.rejectLatestStartGame(source, recipientSubId, selected);
    }
    return;
}

bool MagicStar::PublishP2168ActorIdentity(LatestConnectionSelection const& expected,
                                         std::int64_t unique_id, std::uint64_t runtime_id,
                                         std::string_view actor_type) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(expected.connection_identity, expected);
  if (!record) return false;
  // Native send can reenter with the first SetActorData for this actor.
  record->p2168_minecarts.publish(unique_id, runtime_id, actor_type);
  return true;
}

MinecartIdentities::Identity MagicStar::CaptureP2168Minecart(
    LatestConnectionSelection const& expected, std::uint64_t runtime_id) {
  std::scoped_lock lock(mIngressMutex);
  const auto* record = FindP2168RegistrySendRecord(expected.connection_identity, expected);
  return record ? record->p2168_minecarts.find(runtime_id) : nullptr;
}

bool MagicStar::IsP2168MinecartCurrent(
    LatestConnectionSelection const& expected, MinecartIdentities::Identity const& minecart) {
  std::scoped_lock lock(mIngressMutex);
  const auto* record = FindP2168RegistrySendRecord(expected.connection_identity, expected);
  return record && record->p2168_minecarts.contains(minecart);
}

void MagicStar::RemoveP2168Minecart(LatestConnectionSelection const& expected, std::int64_t unique_id) {
  std::scoped_lock lock(mIngressMutex);
  if (auto* record = FindP2168RegistrySendRecord(expected.connection_identity, expected)) {
    record->p2168_minecarts.remove(unique_id);
  }
}

void MagicStar::ClearP2168Minecarts(LatestConnectionSelection const& expected) {
  std::scoped_lock lock(mIngressMutex);
  if (auto* record = FindP2168RegistrySendRecord(expected.connection_identity, expected)) {
    record->p2168_minecarts.clear();
  }
}

} // namespace magicstar
#endif
