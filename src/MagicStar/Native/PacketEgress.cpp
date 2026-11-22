#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/PacketAdapters/P1001BodyPacket.h"
#include "MagicStar/PacketAdapters/P1001InventoryTransaction.h"
#include "MagicStar/PacketAdapters/P2225ActorData.h"
#include "MagicStar/PacketAdapters/P2225AddActor.h"
#include "MagicStar/PacketAdapters/P2225AddItemActor.h"
#include "MagicStar/PacketAdapters/P2225Animate.h"
#include "MagicStar/PacketAdapters/P2225BlockUpdates.h"
#include "MagicStar/PacketAdapters/P2225CameraPresets.h"
#include "MagicStar/PacketAdapters/P2225ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P2225CraftingData.h"
#include "MagicStar/PacketAdapters/P2225CreativeContent.h"
#include "MagicStar/PacketAdapters/P2225InitialWorldToP2168.h"
#include "MagicStar/PacketAdapters/P2225Inventory.h"
#include "MagicStar/PacketAdapters/P2225PlayerList.h"
#include "MagicStar/PacketAdapters/P2225PlayerMovement.h"
#include "MagicStar/PacketAdapters/P2225ResourcePacks.h"
#include "MagicStar/PacketAdapters/P2225Sound.h"
#include "MagicStar/PacketAdapters/P2225StartGameToP1001.h"
#include "MagicStar/PacketAdapters/PacketWire.h"
#include "MagicStar/PacketAdapters/p2168_actor.h"
#include "MagicStar/PacketAdapters/p2168_attribute_layer.h"
#include "MagicStar/PacketAdapters/p2168_available_commands.h"
#include "MagicStar/PacketAdapters/p2168_block_actor_data.h"
#include "MagicStar/PacketAdapters/p2168_boss_event.h"
#include "MagicStar/PacketAdapters/p2168_crafting_data.h"
#include "MagicStar/PacketAdapters/p2168_creative_content.h"
#include "MagicStar/PacketAdapters/p2168_inventory_egress.h"
#include "MagicStar/PacketAdapters/p2168_item_registry.h"
#include "MagicStar/PacketAdapters/p2168_legacy_telemetry.h"
#include "MagicStar/PacketAdapters/p2168_level_event.h"
#include "MagicStar/PacketAdapters/p2168_map.h"
#include "MagicStar/PacketAdapters/p2168_native_bootstrap.h"
#include "MagicStar/PacketAdapters/p2168_optional_bootstrap.h"
#include "MagicStar/PacketAdapters/p2168_player_skin.h"
#include "MagicStar/PacketAdapters/p2168_position_tracking.h"
#include "MagicStar/PacketAdapters/p2168_primitive_shapes.h"
#include "MagicStar/PacketAdapters/p2168_resource_packs.h"
#include "MagicStar/PacketAdapters/p2168_sound.h"
#include "MagicStar/PacketAdapters/p2168_start_game.h"
#include "MagicStar/PacketAdapters/p2168_terrain_egress.h"
#include "MagicStar/PacketAdapters/p2168_update_equip.h"
#include "MagicStar/PacketAdapters/p2168_update_trade.h"
#include "MagicStar/PacketAdapters/p2193_camera.h"
#include "MagicStar/PacketAdapters/p2193_chat_commands.h"
#include "MagicStar/PacketAdapters/p2193_data_driven_ui.h"
#include "MagicStar/PacketAdapters/p2193_inventory_feedback.h"
#include "MagicStar/PacketAdapters/p2193_pack_controls.h"
#include "MagicStar/PacketAdapters/p2193_player_controls.h"
#include "MagicStar/PacketAdapters/p2193_shared_play.h"
#include "MagicStar/PacketAdapters/p2193_world_content.h"
#include "MagicStar/PacketAdapters/p2193_world_egress.h"
#include "MagicStar/PacketAdapters/p2225_movement_requests.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/network/ClientNetworkSystem.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/ServerNetworkSystem.h"
#include "mc/network/packet/ActorEventPacket.h"
#include "mc/network/packet/AddActorPacket.h"
#include "mc/network/packet/AgentAnimationPacket.h"
#include "mc/network/packet/ClientboundAttributeLayerSyncPacket.h"
#include "mc/network/packet/ClientboundControlSchemeSetPacket.h"
#include "mc/network/packet/ClientboundDataDrivenUIShowScreenPacket.h"
#include "mc/network/packet/ClientboundDataStorePacket.h"
#include "mc/network/packet/ClientboundTextureShiftPacket.h"
#include "mc/network/packet/CommandOutputPacket.h"
#include "mc/network/packet/CompletedUsingItemPacket.h"
#include "mc/network/packet/ContainerClosePacket.h"
#include "mc/network/packet/ContainerOpenPacket.h"
#include "mc/network/packet/ContainerRegistryCleanupPacket.h"
#include "mc/network/packet/DisconnectPacket.h"
#include "mc/network/packet/LocatorBarPacket.h"
#include "mc/network/packet/MovementEffectPacket.h"
#include "mc/network/packet/NpcDialoguePacket.h"
#include "mc/network/packet/PlayStatusPacket.h"
#include "mc/network/packet/PlayerActionPacket.h"
#include "mc/network/packet/PlayerLocationPacket.h"
#include "mc/network/packet/RemoveActorPacket.h"
#include "mc/network/packet/SetActorDataPacket.h"
#include "mc/network/packet/SetDefaultGameTypePacket.h"
#include "mc/network/packet/SetLastHurtByPacket.h"
#include "mc/network/packet/ShowStoreOfferPacket.h"
#include "mc/network/packet/StartGamePacket.h"
#include "mc/network/packet/StructureTemplateDataResponsePacket.h"
#include "mc/network/packet/SubChunkPacket.h"
#include "mc/world/actor/DataItem.h"
#include "mc/world/level/block/definition/ServerBlockProperty.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace magicstar {
namespace {

using packet_adapters::P2193WorldSendDisposition;
using native::Sha256Lowercase;

bool ValidateLegacyLocatorBar(const LocatorBarPacket& packet) {
    constexpr std::size_t kMaxWaypoints = 40000;
    const auto& waypoints = *packet.mWaypoints;
    return waypoints.size() <= kMaxWaypoints && std::ranges::all_of(waypoints, [](const auto& waypoint) {
        return waypoint.mAction <= ServerWaypointGroup::Action::Update;
    });
}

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

P2168InventoryDelivery PrepareP2168InventoryPacket(
    MagicStar& plugin, NetworkIdentifier const& source, Packet const& packet,
    LatestConnectionSelection const& selected, std::uint32_t packet_id,
    std::string&& native, std::string& target) {
    using Delivery = P2168InventoryDelivery;
    using Status = packet_adapters::P2168InventoryStatus;
    if (selected.item_binding) {
      const auto status = packet_adapters::ConvertP2168BoundInventory(
          packet_id, native, target, *selected.item_binding);
      return status == Status::Converted ? Delivery::kImmediate : Delivery::kRejected;
    }
    if (native.empty() || native.size() > packet_adapters::kP2168InventoryBodyBudget)
      return Delivery::kRejected;

    auto status = packet_adapters::ConvertP2168BootstrapInventory(packet_id, native, target);
    auto saved = std::make_unique<packet_adapters::P1001BodyPacket>(packet, std::move(native));
    std::shared_ptr<const packet_adapters::P2168ItemBinding> binding;
    const auto delivery = plugin.RouteP2168EarlyInventory(source, selected, status, saved, binding);
    if (delivery != Delivery::kImmediate) return delivery;
    if (binding) {
      status = packet_adapters::ConvertP2168BoundInventory(packet_id, saved->body(), target, *binding);
    }
    return status == Status::Converted ? Delivery::kImmediate : Delivery::kRejected;
}

template <typename NativeSend>
void SendP2168ItemRegistry(
    MagicStar& plugin,
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId,
    LatestConnectionSelection const& selected,
    NativeSend& origin
) {
    try {
      // A single binding is published for the primary player's connection.
      if (selected.disposition != LatestStartGameDisposition::Convert ||
          recipientSubId != SubClientId::PrimaryClient ||
          packet.mSenderSubId != SubClientId::PrimaryClient) {
        plugin.rejectLatestStartGame(source, recipientSubId, selected);
        return;
      }
      BinaryStream stream;
      packet.write(stream);
      packet_adapters::P2168PreparedItemRegistry prepared;
      if (packet_adapters::PrepareP2168ItemRegistry(
              stream.mBuffer, Sha256Lowercase, prepared) !=
          packet_adapters::P2168ItemRegistryStatus::Converted) {
        plugin.rejectLatestStartGame(source, recipientSubId, selected);
        return;
      }
      packet_adapters::P1001BodyPacket registry_packet(
          packet, std::move(prepared.body));
      const auto binding = std::move(prepared.binding);
      if (!plugin.BeginP2168ItemRegistrySend(source, selected) ||
          !plugin.IsLatestConnectionCurrent(source, selected)) {
        plugin.rejectLatestStartGame(source, recipientSubId, selected);
        return;
      }
      // The native send runs without the ingress lock; publication rechecks
      // this generation.
      origin(source, registry_packet, recipientSubId);
      std::size_t flushed = 0;
      for (;;) {
        P2168InventoryBatch pending;
        if (!plugin.CommitP2168ItemRegistrySend(source, selected, binding, pending)) {
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        if (pending.empty()) break;
        for (const auto& saved : pending) {
          std::string target;
          const auto status = packet_adapters::ConvertP2168BoundInventory(
              static_cast<std::uint32_t>(saved->getId()), saved->body(), target, *binding);
          if (status != packet_adapters::P2168InventoryStatus::Converted ||
              !plugin.IsLatestConnectionCurrent(source, selected)) {
            plugin.getSelf().getLogger().warn(
                "MagicStar p2168_join stage=deferred_inventory_rejected sequence={} packet_id={} bytes={} status={}",
                selected.sequence, static_cast<int>(saved->getId()), saved->body().size(), static_cast<int>(status));
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          packet_adapters::P1001BodyPacket projected(*saved, std::move(target));
          origin(source, projected, recipientSubId);
          ++flushed;
        }
      }
      if (flushed) {
        plugin.getSelf().getLogger().info("MagicStar p2168_join stage=inventory_flushed sequence={} packets={}",
                                          selected.sequence, flushed);
      }
    } catch (...) {
      plugin.rejectLatestStartGame(source, recipientSubId, selected);
    }
}

template <typename NativeSend>
void SendP2168Recipes(
    MagicStar& plugin,
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId,
    LatestConnectionSelection const& selected,
    NativeSend& origin
) {
    using Status = packet_adapters::P2225InventoryConversionStatus;
    const auto reject = [&](MinecraftPacketIds id) {
        plugin.getSelf().getLogger().warn(
            "MagicStar p2168_join stage=outbound_rejected sequence={} packet_id={}",
            selected.sequence, static_cast<int>(id));
        plugin.rejectLatestStartGame(source, recipientSubId, selected);
    };
    if (!selected.item_binding || recipientSubId != SubClientId::PrimaryClient ||
        packet.mSenderSubId != SubClientId::PrimaryClient) {
        reject(packet.getId());
        return;
    }
    try {
        BinaryStream stream;
        packet.write(stream);
        auto pending = std::make_unique<packet_adapters::P1001BodyPacket>(
            packet, std::move(stream.mBuffer));
        P2168RecipeState::Catalog catalog;
        const auto traffic = packet.getId() == MinecraftPacketIds::CraftingData
                                 ? RecipeTraffic::Directory : RecipeTraffic::Unlocks;
        switch (plugin.RouteP2168RecipeSend(source, selected, traffic, pending, catalog)) {
        case RecipeRoute::Deferred:
            return;
        case RecipeRoute::Rejected:
            reject(packet.getId());
            return;
        case RecipeRoute::Ready:
            break;
        }
        while (pending) {
            std::string target;
            P2168RecipeState::Catalog published;
            Status status;
            const auto id = pending->getId();
            if (id == MinecraftPacketIds::CraftingData) {
                using Catalog = packet_adapters::P2168RecipeCatalog;
                auto next = catalog ? std::make_shared<Catalog>(*catalog) : std::make_shared<Catalog>();
                status = packet_adapters::ConvertP2225CraftingDataToP2168(
                    pending->body(), *selected.item_binding, target, nullptr, next.get());
                published = std::move(next);
            } else {
                status = packet_adapters::ConvertP2225RecipeUnlocksToP2168(pending->body(), *catalog, target);
            }
            if (status != Status::Converted || !plugin.IsLatestConnectionCurrent(source, selected)) {
                reject(id);
                return;
            }
            const packet_adapters::P1001BodyPacket projected(*pending, std::move(target));
            origin(source, projected, recipientSubId);
            pending.reset();
            if (!plugin.AdvanceP2168RecipeSend(source, selected, std::move(published), pending, catalog)) {
                // An identity collision can invalidate a still-retained record.
                // Retire that sender so it cannot later expose a stuck queue.
                plugin.rejectLatestStartGame(source, recipientSubId, selected);
                return;
            }
        }
    } catch (...) {
        plugin.rejectLatestStartGame(source, recipientSubId, selected);
    }
}

template <typename NativeSend>
void SendP2193Recipes(
    MagicStar& plugin,
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId,
    LatestConnectionSelection const& selected,
    NativeSend& origin
) {
    using Disposition = P2193WorldSendDisposition;
    using packet_adapters::DescribeP2193WorldPacket;
    auto id = packet.getId();
    const auto route = DescribeP2193WorldPacket(static_cast<std::uint32_t>(id));
    try {
        const auto world = plugin.SelectP2193RecipeSend(selected, route);
        if (world.disposition == Disposition::Skip) return;
        if (world.disposition == Disposition::Forward) {
            BinaryStream stream;
            packet.write(stream);
            auto pending = std::make_unique<packet_adapters::P1001BodyPacket>(
                packet, std::move(stream.mBuffer));
            P2193RecipeState::Catalog catalog;
            const auto traffic = id == MinecraftPacketIds::CraftingData
                                     ? RecipeTraffic::Directory : RecipeTraffic::Unlocks;
            const auto decision = plugin.RouteP2193RecipeSend(selected, world.itemBinding, traffic, pending, catalog);
            if (decision == RecipeRoute::Deferred) return;
            if (decision == RecipeRoute::Ready) {
                for (;;) {
                    id = pending->getId();
                    auto projection = packet_adapters::PrepareP2193WorldPayload(
                        DescribeP2193WorldPacket(static_cast<std::uint32_t>(id)),
                        std::string(pending->body()), {0, world.itemBinding.get(), catalog.get(), nullptr});
                    if (projection.disposition == Disposition::Reject) break;
                    if (projection.disposition == Disposition::Forward) {
                        if (!plugin.IsLatestConnectionCurrent(source, selected)) break;
                        const packet_adapters::P1001BodyPacket outgoing(*pending, std::move(projection.bytes));
                        origin(source, outgoing, recipientSubId);
                    }
                    pending.reset();
                    if (!plugin.AdvanceP2193RecipeSend(
                            selected, world.itemBinding, std::move(projection.nextRecipes), pending, catalog)) break;
                    if (!pending) return;
                }
            }
        }
        plugin.getSelf().getLogger().info(
            "MagicStar p2193_join stage=egress_rejected sequence={} packet_id={}",
            selected.sequence, static_cast<int>(id));
    } catch (...) {}
    plugin.rejectLatestStartGame(source, recipientSubId, selected);
}

template <typename NativeSend>
void SendP2193Packet(
    MagicStar& plugin, NetworkIdentifier const& source, Packet const& packet,
    SubClientId recipientSubId, LatestConnectionSelection const& selected,
    MinecraftPacketIds id, NativeSend& origin,
    std::optional<std::string>* broadcastBlockBody
) {
    const auto disposition = selected.disposition;
    if (recipientSubId != SubClientId::PrimaryClient ||
        packet.mSenderSubId != SubClientId::PrimaryClient) {
      return;
    }
    auto sendControl = [&] {
      try {
        if (plugin.IsLatestConnectionCurrent(source, selected))
          origin(source, packet, recipientSubId);
      } catch (...) {
        plugin.RejectLatestIngressSelection(selected);
      }
    };
    if (plugin.isStopping()) {
      if (IsP2193TerminalControl(packet)) sendControl();
      return;
    }
    const auto wire_id = static_cast<std::uint32_t>(id);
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
          origin(source, *outgoing, recipientSubId);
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
          if (id == MinecraftPacketIds::AvailableCommands) {
            using Catalog = MagicStar::P2193CommandCatalog;
            if (!plugin.SetP2193CommandCatalog(selected, valid ? Catalog::Published : Catalog::Pending))
              return;
          }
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
          if (!packet_adapters::ValidateP2193CameraNotification(wire_id, body.mBuffer)) return;
        } else if (world_content) {
          if (!packet_adapters::PrepareP2193WorldContentNotification(wire_id, body.mBuffer)) return;
        } else if (id == MinecraftPacketIds::ChangeDimension) {
          const auto change = ReadP2193DimensionChange(body.mBuffer);
          if (!change) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          if (!plugin.PublishP2193DimensionChange(selected, *change)) return;
        } else if (id == MinecraftPacketIds::PlayerAction) {
          const auto action = packet_adapters::ReadP2225PlayerActionBody(body.mBuffer);
          if (!action || action->runtime_id != *runtime ||
              action->action != static_cast<std::int32_t>(PlayerActionType::ChangeDimensionAck)) return;
        } else if (!packet_adapters::ValidateP2193SharedPlayNotification(wire_id, body.mBuffer)) {
          return;
        }
        if (plugin.P2193PlayNotificationRuntime(selected, id) == runtime &&
            plugin.IsLatestConnectionCurrent(source, selected)) {
          packet_adapters::P1001BodyPacket validated(packet, std::move(body.mBuffer));
          origin(source, validated, recipientSubId);
        }
      } catch (...) {
        plugin.RejectLatestIngressSelection(selected);
      }
      return;
    }
    auto sendWorld = [&](packet_adapters::P2193WorldRoute route) {
      if (disposition == LatestStartGameDisposition::Reject) return;
      try {
        auto prepared = plugin.PrepareP2193WorldPacket(selected, packet, route, broadcastBlockBody);
        if (prepared.disposition == P2193WorldSendDisposition::Skip) return;
        if (prepared.packet && plugin.IsLatestConnectionCurrent(source, selected)) {
          origin(source, *prepared.packet, recipientSubId);
          if (id == MinecraftPacketIds::JigsawStructureDataPacket || id == MinecraftPacketIds::VoxelShapesPacket ||
              id == MinecraftPacketIds::StartGame || id == MinecraftPacketIds::BiomeDefinitionList ||
              id == MinecraftPacketIds::AvailableActorIDList || id == MinecraftPacketIds::PlayStatus) {
            plugin.getSelf().getLogger().info("MagicStar p2193_join stage=sent sequence={} packet_id={}",
                                              selected.sequence, static_cast<int>(id));
          }
          return;
        }
        plugin.getSelf().getLogger().info("MagicStar p2193_join stage=egress_rejected sequence={} packet_id={}",
                                          selected.sequence, static_cast<int>(id));
      } catch (...) {}
      plugin.rejectLatestStartGame(source, recipientSubId, selected);
    };
    using Send = packet_adapters::P2193ServerSend;
    Send send;
    switch (id) {
      case MinecraftPacketIds::NetworkSettings:
        if (disposition == LatestStartGameDisposition::Negotiating) sendControl();
        return;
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
          SendP2193Recipes(plugin, source, packet, recipientSubId, selected, origin);
        return;
      case MinecraftPacketIds::Disconnect:
        if (IsP2193TerminalControl(packet)) sendControl();
        return;
      case MinecraftPacketIds::PlayStatus: {
        auto status = static_cast<PlayStatusPacket const&>(packet).mStatus;
        if (status == PlayStatus::PlayerSpawn) {
          sendWorld(packet_adapters::DescribeP2193WorldPacket(wire_id));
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
        if (route.payload != packet_adapters::P2193WorldPayload::Unrouted) sendWorld(route);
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
          origin(source, validated, recipientSubId);
        } else {
          origin(source, packet, recipientSubId);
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

template <typename NativeSend>
void SendP2168Packet(
    MagicStar& plugin, NetworkIdentifier const& source, Packet const& packet,
    SubClientId recipientSubId, LatestConnectionSelection const& selected,
    MinecraftPacketIds id, NativeSend& origin,
    std::optional<std::string>* broadcastBlockBody
) {
    const auto disposition = selected.disposition;
    std::optional<packet_adapters::P1001BodyPacket> converted;
    bool omitted = false;
    std::uint64_t forwardedRuntimeId = 0;
    std::optional<std::int64_t> forwardedUniqueId;
    std::optional<std::uint64_t> chestMinecartUpdate;
    const bool primary = recipientSubId == SubClientId::PrimaryClient &&
                         packet.mSenderSubId == SubClientId::PrimaryClient;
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
    if (id == MinecraftPacketIds::ClientboundMatchmakingState ||
        id == MinecraftPacketIds::ClientboundPlayAudioContent) {
      // 2168 has no recipient packet for either optional notification.
      return;
    }
    if (id == MinecraftPacketIds::ClientboundStonecutterSetRecipe) {
      // The legacy screen selects locally and requests the recipe by network ID.
      return;
    }
    if (id == MinecraftPacketIds::SetPassengerOfBlock) {
      // Actor spawns already omit the block seat for 2168.
      return;
    }
    if (id == MinecraftPacketIds::StartGame &&
        (recipientSubId != SubClientId::PrimaryClient ||
         packet.mSenderSubId != SubClientId::PrimaryClient)) return;
    try {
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
          const auto eventDisposition = packet_adapters::ClassifyP2168ActorEvent(
              static_cast<std::uint8_t>(event.mEventId), event.mData,
              selected.item_binding.get());
          if (eventDisposition != EventDisposition::Forward) {
            if (eventDisposition == EventDisposition::OmitWhenSpawned && skipUnadapted()) return;
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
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
            if (selected.item_binding && skipUnadapted()) return;
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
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
          if (!ValidateLegacyLocatorBar(static_cast<const LocatorBarPacket&>(packet))) return;
          if (!plugin.IsLatestConnectionCurrent(source, selected)) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
        }
        if (id == MinecraftPacketIds::RemoveActor) {
          const auto& removal = static_cast<const RemoveActorPacket&>(packet);
          plugin.RemoveP2168ChestMinecart(selected, removal.mEntityId.get().rawID);
        } else if (id == MinecraftPacketIds::ChangeDimension) {
          plugin.ClearP2168ChestMinecarts(selected);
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
      SendP2168ItemRegistry(plugin, source, packet, recipientSubId, selected, origin);
      return;
    }
    if (id == MinecraftPacketIds::CraftingData || id == MinecraftPacketIds::UnlockedRecipes) {
      SendP2168Recipes(plugin, source, packet, recipientSubId, selected, origin);
      return;
    }
    try {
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
            using Status = packet_adapters::P2168LevelEventStatus;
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
              using Status = packet_adapters::P2168LevelEventStatus;
              const auto status = packet_adapters::InspectP2168LevelEventGeneric(nativeBody());
              success = status == Status::kValidated;
              omitted = status == Status::kUnsupported;
              if (success) target = nativeBody();
            }
            break;
          case MinecraftPacketIds::CameraSpline:
            success =
                static_cast<unsigned>(recipientSubId) == 0 &&
                static_cast<unsigned>(packet.mSenderSubId) == 0 &&
                packet_adapters::InspectP2168EmptyCameraSpline(
                    nativeBody()) ==
                    packet_adapters::P2168OptionalBootstrapStatus::kValidated;
            if (success) target = nativeBody();
            break;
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
            const auto delivery = PrepareP2168InventoryPacket(
                plugin, source, packet, selected, static_cast<std::uint32_t>(id), std::move(nativeBody()), target);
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
            const auto& body = nativeBody();
            std::string_view actor_type;
            const auto& update = static_cast<const SetActorDataPacket&>(packet);
            if (primary && std::ranges::any_of(*update.mPackedItems, [](const auto& item) {
                  return item && item->getId() == static_cast<DataItem::ID>(ActorDataIDs::DisplayTileRuntimeId) &&
                         item->getType() == DataItemType::Int;
                }) && plugin.IsP2168ChestMinecart(selected, update.mId.get().rawID)) {
              actor_type = packet_adapters::kP2168ChestMinecartType;
              chestMinecartUpdate = update.mId.get().rawID;
            }
            success = packet_adapters::ConvertP2225ActorDataToP2168(body, target, actor_type) ==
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
          case MinecraftPacketIds::StartGame: {
            packet_adapters::P2225StartGameSourceMetadata metadata;
            success = packet_adapters::ConvertP2225StartGameToP2168Vanilla(
                          nativeBody(), target, metadata, Sha256Lowercase) ==
                      packet_adapters::StartGameConversionStatus::Converted;
            if (success) {
              auto const& native =
                  static_cast<StartGamePacket const&>(packet);
              // Compare the parsed source fields with the actual native
              // packet, never the rewritten checksum.
              success =
                  metadata.checksum ==
                      static_cast<std::uint64_t>(
                          native.mServerBlockTypeRegistryChecksum) &&
                  metadata.block_properties ==
                      native.mBlockProperties.get().size() &&
                  metadata.hashes ==
                      static_cast<bool>(native.mBlockNetworkIdsAreHashes) &&
                  metadata.client_generation ==
                      static_cast<bool>(
                          native.mServerEnabledClientSideGeneration);
              if (success) {
                std::size_t offset = 0;
                auto entityId =
                    packet_adapters::wire::readVarUInt<std::uint64_t>(target,
                                                                      offset);
                auto runtime =
                    packet_adapters::wire::readVarUInt<std::uint64_t>(target,
                                                                      offset);
                success = entityId && runtime &&
                          *runtime == native.mRuntimeId.get().rawID;
                if (success) {
                  forwardedRuntimeId = *runtime;
                  forwardedUniqueId = native.mEntityId.get().rawID;
                }
              }
            }
            break;
          }
          case MinecraftPacketIds::FullChunkData:
          case MinecraftPacketIds::SubChunkPacket:
          case MinecraftPacketIds::DimensionDataPacket:
            success = packet_adapters::PrepareP2168TerrainEgress(
                static_cast<std::uint32_t>(id), nativeBody(), target);
            break;
          case MinecraftPacketIds::UpdateBlock:
          case MinecraftPacketIds::UpdateBlockSynced:
          case MinecraftPacketIds::UpdateSubChunkBlocks:
            if (broadcastBlockBody && *broadcastBlockBody) {
              target = **broadcastBlockBody;
              success = true;
            } else {
              success = packet_adapters::PrepareP2168TerrainEgress(
                  static_cast<std::uint32_t>(id), nativeBody(), target);
              if (success && broadcastBlockBody) broadcastBlockBody->emplace(target);
            }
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
          converted.emplace(packet, std::move(target));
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
      if (id == MinecraftPacketIds::StartGame) {
        if (!forwardedUniqueId) {
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        const P2168StartGameIdentity player{forwardedRuntimeId, *forwardedUniqueId};
        switch (plugin.ReserveP2168StartGame(source, selected, player)) {
          case P2168StartGameSend::Reserved:
            origin(source, *converted, recipientSubId);
            plugin.CompleteP2168StartGame(source, selected, player);
            break;
          case P2168StartGameSend::Rejected:
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            break;
          case P2168StartGameSend::Coalesced:
            break;
        }
        return;
      }
      if (id == MinecraftPacketIds::AddActor && primary) {
        const auto& spawn = static_cast<const AddActorPacket&>(packet);
        if (!plugin.PublishP2168ActorIdentity(selected, spawn.mEntityId.get().rawID,
                                              spawn.mRuntimeId.get().rawID, spawn.mActorType.get())) return;
      }
      if (chestMinecartUpdate && !plugin.IsP2168ChestMinecart(selected, *chestMinecartUpdate)) return;
      origin(source, *converted, recipientSubId);
      if (id == MinecraftPacketIds::LegacyTelemetryEvent) {
        plugin.ObserveP2168Telemetry(selected, packet_adapters::P2168TelemetryStatus::Converted);
      }
    } catch (...) {
      plugin.rejectLatestStartGame(source, recipientSubId, selected);
    }
    return;
}

template <typename NativeSend>
void SendP1001Packet(
    MagicStar& plugin, NetworkIdentifier const& source, Packet const& packet,
    SubClientId recipientSubId, LatestConnectionSelection const& selected,
    MinecraftPacketIds id, NativeSend& origin
) {
    const auto disposition = selected.disposition;
    if (id != MinecraftPacketIds::StartGame && id != MinecraftPacketIds::ResourcePacksInfo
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
        origin(source, packet, recipientSubId);
        return;
    }
    std::optional<packet_adapters::P1001BodyPacket> converted;
    bool omitted = false;
    std::uint64_t forwardedRuntimeId = 0;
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
            origin(source, group, recipientSubId);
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
            if (id == MinecraftPacketIds::StartGame) {
                packet_adapters::P2225StartGameRegistryFields registry;
                auto conversion = packet_adapters::convertP2225StartGameToP1001(stream.mBuffer, target, registry);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::StartGameConversionStatus::Converted;
                if (success) {
                    auto const& native = static_cast<StartGamePacket const&>(packet);
                    success = registry.checksum == static_cast<std::uint64_t>(native.mServerBlockTypeRegistryChecksum)
                        && registry.blockProperties == native.mBlockProperties.get().size()
                        && registry.hashes == static_cast<bool>(native.mBlockNetworkIdsAreHashes);
                    if (success) {
                        std::size_t runtimeOffset = 0;
                        auto entityId = packet_adapters::wire::readVarUInt<std::uint64_t>(target, runtimeOffset);
                        auto runtime = packet_adapters::wire::readVarUInt<std::uint64_t>(target, runtimeOffset);
                        if (entityId && runtime && *runtime == native.mRuntimeId.get().rawID) {
                            forwardedRuntimeId = *runtime;
                        }
                    }
                    if (success) {
                        plugin.observeLatestBlockDefinitions(source, selected, native);
                        plugin.getSelf().getLogger().info(
                            "MagicStar latest_block_registry stage=start_game_fields_verified checksum={} block_properties={} hashes={}",
                            registry.checksum, registry.blockProperties, registry.hashes);
                    } else { status = static_cast<int>(packet_adapters::StartGameConversionStatus::InvalidCanonicalBody); }
                }
            } else if (id == MinecraftPacketIds::UpdateBlock || id == MinecraftPacketIds::UpdateBlockSynced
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
                auto conversion = packet_adapters::convertP2225AnimateToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::AnimateConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::PlayerEquipment) {
                auto conversion = packet_adapters::convertP2225MobEquipmentToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225InventoryConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::InventoryTransaction) {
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
    origin(source, *converted, recipientSubId);
    if (id == MinecraftPacketIds::StartGame) {
        plugin.markLatestStartGameForwarded(source, selected, forwardedRuntimeId, recipientSubId);
    }
    if (id == MinecraftPacketIds::StartGame || id == MinecraftPacketIds::ResourcePacksInfo
        || id == MinecraftPacketIds::ResourcePackStack) {
        plugin.getSelf().getLogger().info("MagicStar latest_start_game stage=forwarded packet_id={}", static_cast<int>(id));
    }
}

template <typename NativeSend>
void DispatchLatestSend(
    MagicStar& plugin,
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId,
    LatestConnectionSelection const& selected,
    NativeSend&& origin,
    std::optional<std::string>* broadcastBlockBody = nullptr
) {
    try {
        if (!plugin.IsLatestConnectionCurrent(source, selected)) { return; }
    } catch (...) { return; }
    auto id = packet.getId();
    auto disposition = selected.disposition;
    if (disposition == LatestStartGameDisposition::PassOriginal) { origin(source, packet, recipientSubId); return; }
    if (!selected.peer) { return; }
    if (selected.protocol == 2193) {
        SendP2193Packet(plugin, source, packet, recipientSubId, selected, id, origin, broadcastBlockBody);
        return;
    }
    if (plugin.isStopping()) return;
    if (id == MinecraftPacketIds::PlayStatus || id == MinecraftPacketIds::Disconnect) {
        // Rejection emits these controls; routing them back into rejection would recurse.
        std::optional<packet_adapters::P1001BodyPacket> projected;
        if (id == MinecraftPacketIds::Disconnect && selected.protocol == 2168) {
          try {
            BinaryStream stream;
            packet.write(stream);
            std::string target;
            if (packet_adapters::ProjectP2225DisconnectReasonToP2168(
                    stream.mBuffer, target)) {
              projected.emplace(packet, std::move(target));
            }
          } catch (...) {
            // Keep the native terminal control available if projection fails.
          }
        }
        if (plugin.IsLatestConnectionCurrent(source, selected)) {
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
    if (id == MinecraftPacketIds::NetworkSettings) {
      if (disposition == LatestStartGameDisposition::Negotiating &&
          static_cast<unsigned>(recipientSubId) == 0 &&
          static_cast<unsigned>(packet.mSenderSubId) == 0 &&
          plugin.IsLatestConnectionCurrent(source, selected)) {
        origin(source, packet, recipientSubId);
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
    plugin.observeLatestJoinSend(source, selected, id);
    if (selected.protocol == 2168) {
        SendP2168Packet(plugin, source, packet, recipientSubId, selected, id, origin, broadcastBlockBody);
        return;
    }
    if (selected.protocol == 1001) {
        SendP1001Packet(plugin, source, packet, recipientSubId, selected, id, origin);
        return;
    }
    plugin.rejectLatestStartGame(source, recipientSubId, selected);
}

} // namespace

bool MagicStar::PublishP2168ActorIdentity(LatestConnectionSelection const& expected,
                                         std::int64_t unique_id, std::uint64_t runtime_id,
                                         std::string_view actor_type) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(expected.connection_identity, expected);
  if (!record) return false;
  auto& minecarts = record->p2168_chest_minecarts;
  std::erase_if(minecarts, [&](const auto& actor) {
    return actor.unique_id == unique_id || actor.runtime_id == runtime_id;
  });
  // Native send can reenter with the first SetActorData for this actor.
  if (actor_type == packet_adapters::kP2168ChestMinecartType) {
    minecarts.push_back({unique_id, runtime_id});
  }
  return true;
}

bool MagicStar::IsP2168ChestMinecart(LatestConnectionSelection const& expected, std::uint64_t runtime_id) {
  std::scoped_lock lock(mIngressMutex);
  const auto* record = FindP2168RegistrySendRecord(expected.connection_identity, expected);
  return record && std::ranges::any_of(record->p2168_chest_minecarts, [&](const auto& actor) {
    return actor.runtime_id == runtime_id;
  });
}

void MagicStar::RemoveP2168ChestMinecart(LatestConnectionSelection const& expected, std::int64_t unique_id) {
  std::scoped_lock lock(mIngressMutex);
  if (auto* record = FindP2168RegistrySendRecord(expected.connection_identity, expected)) {
    std::erase_if(record->p2168_chest_minecarts, [&](const auto& actor) { return actor.unique_id == unique_id; });
  }
}

void MagicStar::ClearP2168ChestMinecarts(LatestConnectionSelection const& expected) {
  std::scoped_lock lock(mIngressMutex);
  if (auto* record = FindP2168RegistrySendRecord(expected.connection_identity, expected)) {
    record->p2168_chest_minecarts.clear();
  }
}

P2193PreparedWorldPacket MagicStar::PrepareP2193WorldPacket(
    LatestConnectionSelection const& expected, Packet const& packet, packet_adapters::P2193WorldRoute route,
    std::optional<std::string>* broadcastBlockBody) {
  if (expected.protocol != 2193 || expected.disposition != LatestStartGameDisposition::Joining) return {};
  using Disposition = P2193WorldSendDisposition;
  std::uint64_t runtimeId = 0;
  P2193WorldPublication::Selection selected;
  {
    std::scoped_lock lock(mIngressMutex);
    const auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
    if (!record) return {};
    selected = record->p2193_world.select(
        route, {record->p2193_resources.stackConfirmed(), record->startGameForwarded});
    if (selected.disposition != Disposition::Forward) return {selected.disposition, {}};
    runtimeId = record->startGameRuntimeId;
  }

  if (route.payload != packet_adapters::P2193WorldPayload::BlockUpdate) broadcastBlockBody = nullptr;
  packet_adapters::P2193PreparedWorldPayload projected;
  if (broadcastBlockBody && *broadcastBlockBody) {
    projected = {Disposition::Forward, **broadcastBlockBody};
  } else {
    BinaryStream native;
    packet.write(native);
    projected = packet_adapters::PrepareP2193WorldPayload(
        route, std::move(native.mBuffer),
        {runtimeId, selected.itemBinding.get(), nullptr, Sha256Lowercase});
    if (projected.disposition != Disposition::Forward) return {projected.disposition, {}};
    if (broadcastBlockBody) broadcastBlockBody->emplace(projected.bytes);
  }
  auto outgoing = std::make_unique<packet_adapters::P1001BodyPacket>(packet, std::move(projected.bytes));
  const auto publication = CommitP2193WorldPacket(expected, route, selected, projected);
  if (publication != Disposition::Forward) return {publication, {}};
  return {Disposition::Forward, std::move(outgoing)};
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
    DispatchLatestSend(plugin, source, packet, recipientSubId, selected,
        [&network, sendOriginal](NetworkIdentifier const& target, Packet const& outgoing, SubClientId subId) {
            sendOriginal(network, target, outgoing, subId);
        });
}

void native::sendBroadcast(
    LoopbackPacketSender& sender,
    std::vector<NetworkIdentifierWithSubId> const& recipients,
    Packet const& packet,
    BroadcastOrigin const& origin,
    SingleSend sendOriginal
) {
    auto& plugin = MagicStar::getInstance();
    auto callback = plugin.enterNativeCallback();
    if (!callback && !plugin.isStopping()) {
        (sender.*origin)(recipients, packet);
        return;
    }
    auto id = packet.getId();
    bool legacyCovered = id == MinecraftPacketIds::PlayerList ||
                         id == MinecraftPacketIds::SetActorData ||
                         id == MinecraftPacketIds::AddActor ||
                         id == MinecraftPacketIds::MoveDeltaActor ||
                         id == MinecraftPacketIds::PlayerEquipment ||
                         id == MinecraftPacketIds::Animate ||
                         id == MinecraftPacketIds::PlaySound ||
                         id == MinecraftPacketIds::ClientboundUpdateSoundData ||
                         id == MinecraftPacketIds::RecordStarted ||
                         id == MinecraftPacketIds::NetworkSettings;
    struct Target {
        std::unique_ptr<NetworkIdentifier> id;
        SubClientId subId;
        LatestConnectionSelection selection;
    };
    std::vector<Target> targets;
    const bool reuseBlockBody = id == MinecraftPacketIds::UpdateBlock ||
                                id == MinecraftPacketIds::UpdateBlockSynced ||
                                id == MinecraftPacketIds::UpdateSubChunkBlocks;
    std::size_t blockTargets2168 = 0;
    std::size_t blockTargets2193 = 0;
    // A recipient can bind a 2193 route while a mixed broadcast is collected.
    // Use the captured generation at the final native send in this mode.
    bool split = plugin.IsLatestLoginProtocolReady(2193);
    try {
        targets.reserve(recipients.size());
        for (auto const& recipient : recipients) {
            auto snapshot = native::snapshotOutboundIdentifier(recipient.id);
            if (!snapshot) { return; }
            auto selection = plugin.SelectLatestConnection(*snapshot);
            if (selection.disposition != LatestStartGameDisposition::PassOriginal
                && (selection.protocol != 1001 || legacyCovered
                    || selection.disposition != LatestStartGameDisposition::Convert)) { split = true; }
            if (reuseBlockBody) {
                blockTargets2168 += selection.protocol == 2168 &&
                    selection.disposition == LatestStartGameDisposition::Convert;
                blockTargets2193 += selection.protocol == 2193 &&
                    selection.disposition == LatestStartGameDisposition::Joining;
            }
            targets.push_back({std::move(snapshot), recipient.subClientId, std::move(selection)});
        }
    } catch (...) { return; }
    if (!split) { (sender.*origin)(recipients, packet); return; }
    auto& network = std::visit(
        [](auto const& reference) -> NetworkSystem& { return reference.get(); },
        static_cast<ClientOrServerNetworkSystemRef::BaseT&>(sender.mNetwork.get())
    );
    // These projections depend only on this broadcast's body and a fixed
    // target block table. The packet header and admission remain per recipient.
    std::optional<std::string> blockBody2168;
    std::optional<std::string> blockBody2193;
    for (auto const& target : targets) {
        if (plugin.IsLatestConnectionCurrent(*target.id, target.selection)) {
            std::optional<std::string>* blockBody = nullptr;
            if (target.selection.protocol == 2168 && blockTargets2168 > 1) blockBody = &blockBody2168;
            if (target.selection.protocol == 2193 && blockTargets2193 > 1) blockBody = &blockBody2193;
            DispatchLatestSend(plugin, *target.id, packet, target.subId, target.selection,
                [&network, sendOriginal](NetworkIdentifier const& source, Packet const& outgoing, SubClientId subId) {
                    sendOriginal(network, source, outgoing, subId);
                }, blockBody);
        }
    }
}

} // namespace magicstar
#endif
