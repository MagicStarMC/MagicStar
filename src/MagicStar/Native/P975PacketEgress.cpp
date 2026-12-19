#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/BlockRegistrySnapshot.h"
#include "MagicStar/Native/ItemRegistryAccess.h"
#include "MagicStar/Native/LegacyPacketObservation.h"
#include "MagicStar/Native/LegacyTranslation.h"
#include "MagicStar/Native/P2225CompatibilityChecks.h"
#include "MagicStar/Native/P975ItemAccess.h"
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/PacketAdapters/Common/LegacyOffhandFeedback.h"
#include "MagicStar/PacketAdapters/Common/LegacyPlayerNotices.h"
#include "MagicStar/PacketAdapters/P1001/P1001BodyPacket.h"
#include "MagicStar/PacketAdapters/P2168/P2168OptionalBootstrap.h"
#include "MagicStar/PacketAdapters/P2193/P2193GearContent.h"
#include "MagicStar/PacketAdapters/P2225/P2225LocatorBar.h"
#include "MagicStar/PacketAdapters/P975/P975Actor.h"
#include "MagicStar/PacketAdapters/P975/P975AvailableCommands.h"
#include "MagicStar/PacketAdapters/P975/P975Biome.h"
#include "MagicStar/PacketAdapters/P975/P975BlockActor.h"
#include "MagicStar/PacketAdapters/P975/P975Camera.h"
#include "MagicStar/PacketAdapters/P975/P975Catalogs.h"
#include "MagicStar/PacketAdapters/P975/P975Environment.h"
#include "MagicStar/PacketAdapters/P975/P975Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975InitialWorld.h"
#include "MagicStar/PacketAdapters/P975/P975ItemRegistry.h"
#include "MagicStar/PacketAdapters/P975/P975ItemStack.h"
#include "MagicStar/PacketAdapters/P975/P975LevelEvent.h"
#include "MagicStar/PacketAdapters/P975/P975NativeBootstrap.h"
#include "MagicStar/PacketAdapters/P975/P975PacketRoutes.h"
#include "MagicStar/PacketAdapters/P975/P975PlayerPresentation.h"
#include "MagicStar/PacketAdapters/P975/P975ResourcePacks.h"
#include "MagicStar/PacketAdapters/P975/P975Sound.h"
#include "MagicStar/PacketAdapters/P975/P975StartGame.h"
#include "MagicStar/PacketAdapters/P975/P975World.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/Bedrock.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/deps/core/utility/ReadOnlyBinaryStream.h"
#include "mc/network/MinecraftPackets.h"
#include "mc/network/packet/StartGamePacket.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/block/definition/ServerBlockProperty.h"
#include "mc/world/level/storage/LevelData.h"

namespace magicstar {
namespace {
using namespace packet_adapters;
using Id = MinecraftPacketIds;

P975InventoryStatus ConvertInventory(Id id, std::string_view body, std::string& target,
                                     P975ItemResolvers const& items) {
    switch (id) {
    case Id::InventoryContent:
        return ConvertP2225InventoryToP975(P975InventoryPacket::Content, body, target, items);
    case Id::InventorySlot:
        return ConvertP2225InventoryToP975(P975InventoryPacket::Slot, body, target, items);
    case Id::InventoryTransaction:
        return ConvertP2225InventoryTransactionBodyToP975(body, target, items);
    default:
        return P975InventoryStatus::Unsupported;
    }
}

bool ConvertStartGame(std::string_view body, StartGamePacket const& packet, std::string& target) {
    P975StartGameSourceMetadata metadata;
    if (ConvertP2225StartGameToP975Vanilla(body, target, metadata,
            {detail::kP975TargetRegistryChecksum, false}, native::Sha256Lowercase) != StartGameConversionStatus::Converted)
        return false;
    detail::StartGameCursor cursor(target);
    const auto uniqueId = cursor.signed64();
    const auto runtimeId = cursor.var64();
    return cursor.valid() && uniqueId == packet.mEntityId.get().rawID && runtimeId == packet.mRuntimeId.get().rawID &&
        metadata.checksum == static_cast<std::uint64_t>(packet.mServerBlockTypeRegistryChecksum) &&
        metadata.hashes == static_cast<bool>(packet.mBlockNetworkIdsAreHashes) &&
        metadata.client_generation == static_cast<bool>(packet.mServerEnabledClientSideGeneration) &&
        metadata.block_properties == packet.mBlockProperties.get().size();
}

bool ConvertNotification(Id id, std::string_view body, std::string& target,
                         P975InventoryState::BindingPtr const& binding, std::uint64_t recipient) {
    using Pack = ResourcePackConversionStatus;
    using Inventory = P975InventoryStatus;
    using Actor = P2225ActorDataConversionStatus;
    using Terrain = P2225ChunkConversionStatus;
    using Movement = PlayerMovementConversionStatus;
    switch (id) {
    case Id::ResourcePacksInfo: return ConvertP2225ResourcePacksInfoToP975(body, target) == Pack::Converted;
    case Id::ResourcePackStack: return ConvertP2225ResourcePackStackToP975(body, target) == Pack::Converted;
    case Id::ResourcePackDataInfo: return ConvertP2225ResourcePackDataInfoToP975(body, target) == Pack::Converted;
    case Id::ResourcePackChunkData: return ConvertP2225ResourcePackChunkDataToP975(body, target) == Pack::Converted;
    case Id::PlayerEquipment:
        return binding && ConvertP2225InventoryToP975(P975InventoryPacket::MobEquipment,
            body, target, native::MakeP975ItemResolvers(binding), recipient) == Inventory::Converted;
    case Id::MobArmorEquipment:
        return binding && ConvertP2225InventoryToP975(P975InventoryPacket::ArmourEquipment,
            body, target, native::MakeP975ItemResolvers(binding), recipient) == Inventory::Converted;
    case Id::CreativeContent: return binding && ConvertP2225CreativeContentToP975(body, *binding, target) == Inventory::Converted;
    case Id::CompletedUsingItem:
        return ProjectCompletedItemUse(body, target, [&](auto item) {
            return binding ? binding->TargetId(item) : std::nullopt;
        });
    case Id::ActorEvent:
        return ProjectActorEvent(body, target, ActorEventPosition::Optional, [&](auto item) {
            return binding ? binding->TargetId(item) : std::nullopt;
        }, p975_gameplay::actorEvent);
    case Id::ItemStackResponse: return ConvertP2225ItemStackResponseBodyToP975(body, target) == Inventory::Converted;
    case Id::CameraPresets: return ConvertP2225CameraPresetsToP975(body, target) == CameraPresetsStatus::Converted;
    case Id::CameraSpline: return ConvertP2225CameraSplineToP975(body, target) == CameraPresetsStatus::Converted;
    case Id::Text: return ConvertP2225TextToP975(body, target) == P975PresentationStatus::kConverted;
    case Id::PlayerSkin: return ConvertP2225PlayerSkinToP975(body, target) == P975PresentationStatus::kConverted;
    case Id::BiomeDefinitionList: return ConvertP2225BiomeDefinitionListToP975(body, target) == P975BiomeStatus::Converted;
    case Id::PlaySound: return ConvertP2225PlaySoundToP975(body, target) == SoundConversionStatus::Converted;
    case Id::LevelSoundEvent: return ConvertP2225LevelSoundEventToP975(body, target) == SoundConversionStatus::Converted;
    case Id::LevelEvent:
        return ConvertP2225LevelEventForLegacy(body, target, ProjectP2225BlockNetworkIdToP975, [&](auto item) {
            return binding ? binding->TargetId(item) : std::nullopt;
        }) == P975LevelEventStatus::Converted;
    case Id::TileEvent: return ConvertP2225BlockEventToP975(body, target) == P975LevelEventStatus::Converted;
    case Id::LevelEventGeneric: return ConvertP2225LevelEventGenericToP975(body, target) == P975LevelEventStatus::Converted;
    case Id::BlockActorData: return ConvertP2225BlockActorDataToP975(body, target) == P975BlockActorStatus::kConverted;
    case Id::AddPlayer: return binding && ConvertP2225AddPlayerToP975(body, target, native::MakeP975ItemResolvers(binding)) == Actor::Converted;
    case Id::AddActor: return ConvertP2225AddActorToP975(body, target) == Actor::Converted;
    case Id::AddItemActor: return binding && ConvertP2225AddItemActorToP975(body, target, native::MakeP975ItemResolvers(binding)) == Actor::Converted;
    case Id::SetActorData: return ConvertP2225ActorDataToP975(body, target) == Actor::Converted;
    case Id::Animate: return ProjectP2225LegacyAnimate(body, target) == AnimateConversionStatus::Converted;
    case Id::UpdateAbilitiesPacket: return ConvertP2225UpdateAbilitiesToP975(body, target) == Actor::Converted;
    case Id::FullChunkData: return ConvertP2225LevelChunkToP975(body, target) == Terrain::Converted;
    case Id::SubChunkPacket: return ConvertP2225SubChunkToP975(body, target) == Terrain::Converted;
    case Id::UpdateBlock: case Id::UpdateBlockSynced: case Id::UpdateSubChunkBlocks:
        return ConvertP2225BlockUpdateToP975(static_cast<std::uint32_t>(id), body, target) == Terrain::Converted;
    case Id::MovePlayer: return ConvertP2225MovePlayerToP975(body, target) == Movement::Converted;
    case Id::MoveAbsoluteActor:
        return ConvertP2225GameplayToP975(static_cast<std::uint32_t>(id), body, target) == P975GameplayStatus::Converted;
    case Id::MoveDeltaActor: return ConvertP2225MoveActorDeltaToP975(body, target) == Movement::Converted;
    case Id::DimensionDataPacket: return ConvertP2225DimensionDataToP975(body, target) == DimensionData975Status::Converted;
    case Id::GraphicsParameterOverridePacket: return ConvertP2225GraphicsBodyToP975(body, target) == P975EnvironmentStatus::Converted;
    case Id::ClientboundAttributeLayerSyncPacket: return ConvertP2225AttributeLayerBodyToP975(body, target) == P975EnvironmentStatus::Converted;
    default: return ProjectLegacyPlayerNotice(975, static_cast<std::uint32_t>(id), body, target, recipient);
    }
}

bool EssentialP975Notification(Id id) {
    switch (id) {
    case Id::StartGame: case Id::ServerToClientHandshake: case Id::ResourcePacksInfo:
    case Id::ResourcePackStack: case Id::ResourcePackDataInfo: case Id::ResourcePackChunkData:
    case Id::ItemRegistryPacket: case Id::InventoryContent: case Id::InventorySlot:
    case Id::InventoryTransaction: case Id::CreativeContent: case Id::ItemStackResponse:
    case Id::PlayerList: case Id::BiomeDefinitionList: case Id::DimensionDataPacket:
    case Id::FullChunkData: case Id::SubChunkPacket: case Id::ClientCacheMissResponsePacket:
        return true;
    default: return false;
    }
}
} // namespace

bool native::validateP2225ToP975Bootstrap(ll::mod::NativeMod& mod) {
    try {
        auto level = ll::service::getLevel();
        if (!level || level->getLevelData().getBaseGameVersion().mSemVersion->asString() != "*") return false;
        NativeBlockRegistryFailure failure;
        const auto snapshot = collectNativeBlockRegistry(*level, failure);
        if (!snapshot || snapshot->states.size() != detail::kP975BlockProjectionRows.size()) return false;
        for (const auto& state : snapshot->states) {
            if (!MatchesP975BlockProjectionSource(state.networkId, state.rawHash)) return false;
        }
        auto packet = MinecraftPackets::createPacket(Id::StartGame);
        auto decoded = MinecraftPackets::createPacket(Id::StartGame);
        if (!packet || !decoded) return false;
        auto& start = static_cast<StartGamePacket&>(*packet);
        auto& version = start.mSettings->mBaseGameVersion.get();
        version.mSemVersion->mValidVersion = true;
        version.mSemVersion->mAnyVersion = true;
        version.mNeverCompatible = false;
        start.mBlockNetworkIdsAreHashes = true;
        start.mRuntimeId->rawID = 42;
        start.mServerBlockTypeRegistryChecksum = 12789841100920408796ULL;
        BinaryStream source;
        start.write(source);
        ReadOnlyBinaryStream input(std::string_view(source.mBuffer), false);
        if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != source.mBuffer.size()) return false;
        BinaryStream roundtrip;
        decoded->write(roundtrip);
        std::string target;
        if (roundtrip.mBuffer != source.mBuffer || !ConvertStartGame(source.mBuffer, start, target)) return false;
        mod.getLogger().info("MagicStar p975_bootstrap stage=native_contracts_verified states={}", snapshot->states.size());
        return true;
    } catch (...) { return false; }
}

void MagicStar::SendP975Packet(NetworkIdentifier const& source, Packet const& packet, SubClientId subId,
                              LatestConnectionSelection const& selected, native::PacketSend const& origin) {
    const auto id = packet.getId();
    const auto wireId = static_cast<std::uint32_t>(id);
    static native::LegacyPacketObservation observation;
    const auto omit = [&] { observation.note(getSelf(), 975, wireId, "notification_omitted"); };
    const auto reject = [&] {
        if (origin.matchesRecipient(*this, source, packet, subId, selected))
            rejectLatestStartGame(source, subId, selected);
    };
    const auto current = [&] { return IsCurrentLegacyWorldSelection(source, selected); };
    const auto recordLocked = [&] { return FindLegacyWorldRecord(selected.connection_identity, selected); };
    if (subId != SubClientId::PrimaryClient || packet.mSenderSubId != SubClientId::PrimaryClient ||
        selected.disposition != LatestStartGameDisposition::Convert || !current()) return;
    if (OmitP975ServerPacket(wireId)) { omit(); return; }

    try {
        native::LegacyPacketBodyStream packetStream(id, mTranslationCache.get());
        auto& stream = packetStream.stream();
        const auto send = [&](Packet const& original, std::string target, TranslationCacheAccess::Body shared = {}) {
            if (!current()) return false;
            if (shared) {
                const P1001BodyPacket converted(std::move(shared), original);
                if (!origin.sendCurrent(*this, source, converted, subId, selected)) return false;
            } else {
                const P1001BodyPacket converted(original, std::move(target));
                if (!origin.sendCurrent(*this, source, converted, subId, selected)) return false;
            }
            return origin.matchesRecipient(*this, source, original, subId, selected);
        };
        if (id == Id::SubChunkPacket && mTranslationCache) {
            if (auto shared = native::findNativeSubChunkTranslation(*mTranslationCache, selected.protocol, packet,
                                                                   stream)) {
                (void)send(packet, {}, std::move(shared));
                return;
            }
        }
        packet.write(stream);
        const auto body = std::string_view(stream.mBuffer);
        const TranslationCacheAccess cache{mTranslationCache.get(), selected.protocol, wireId, body};
        std::string target;
        if (id == Id::UpdateEquip || id == Id::UpdateTrade) {
            const auto& binding = selected.p975_item_binding;
            if (binding && (id == Id::UpdateEquip ? ValidateLegacyUpdateEquip(body, *binding) :
                ValidateLegacyUpdateTrade(body, *binding, ProjectP2225BlockNetworkIdToP975))) {
                if (current()) (void)origin.sendCurrent(*this, source, packet, subId, selected);
            } else omit();
            return;
        }
        if (id == Id::StartGame) {
            const auto& start = static_cast<StartGamePacket const&>(packet);
            if (!ConvertStartGame(body, start, target)) { reject(); return; }
            const P1001BodyPacket outgoing(packet, std::move(target));
            P2168StartGameReservation attempt{{start.mRuntimeId.get().rawID, start.mEntityId.get().rawID}};
            switch (ReserveP2168StartGame(source, selected, attempt)) {
            case P2168StartGameSend::Reserved:
                CompleteP2168StartGame(source, selected, attempt, InvokeStartGame(
                    [&] { return current() && origin.sendCurrent(*this, source, outgoing, subId, selected); },
                    [&] { return origin.matchesRecipient(*this, source, outgoing, subId, selected); }));
                break;
            case P2168StartGameSend::Rejected: reject(); break;
            case P2168StartGameSend::Coalesced: break;
            }
            return;
        }
        if (id == Id::ItemRegistryPacket) {
            P975PreparedItemRegistry prepared;
            auto shared = cache.find(&prepared.binding);
            if (!shared) {
                if (PrepareP975ItemRegistry(body, native::Sha256Lowercase, prepared) != P975ItemRegistryStatus::Converted) {
                    reject(); return;
                }
                shared = cache.remember(prepared.body, prepared.binding,
                    sizeof(P975ItemBinding) + 3 * prepared.binding->size() * sizeof(void*));
            }
            bool reserved = false;
            {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = recordLocked()) reserved = record->p975_inventory.beginRegistrySend();
            }
            if (!reserved || !send(packet, std::move(prepared.body), std::move(shared))) { reject(); return; }
            const auto items = native::MakeP975ItemResolvers(prepared.binding);
            for (;;) {
                P975InventoryState::RegistrySendStep step = P975InventoryState::Rejected{};
                {
                    std::scoped_lock lock(mIngressMutex);
                    if (auto* record = recordLocked()) step = record->p975_inventory.advanceRegistrySend(prepared.binding);
                }
                if (std::holds_alternative<P975InventoryState::Published>(step)) return;
                const auto* batch = std::get_if<P975InventoryState::Batch>(&step);
                if (!batch) { reject(); return; }
                for (const auto& pending : *batch) {
                    if (ConvertInventory(pending->getId(), pending->body(), target, items) != P975InventoryStatus::Converted ||
                        !send(*pending, std::move(target))) { reject(); return; }
                }
            }
        }
        if (id == Id::InventoryContent || id == Id::InventorySlot || id == Id::InventoryTransaction) {
            if (id == Id::InventoryTransaction && OmitLegacyOffhandShieldFeedback(
                    selected.protocol, selected.recipientRuntimeId, body, native::ResolveNumericItem)) {
                observation.note(getSelf(), selected.protocol, wireId, "offhand_shield_feedback_omitted");
                return;
            }
            auto binding = selected.p975_item_binding;
            auto status = ConvertInventory(id, body, target, native::MakeP975ItemResolvers(binding));
            if (!binding) {
                auto saved = std::make_unique<P1001BodyPacket>(packet, std::move(stream.mBuffer));
                auto route = P2168InventoryDelivery::kRejected;
                {
                    std::scoped_lock lock(mIngressMutex);
                    if (auto* record = recordLocked()) route = record->p975_inventory.route(status, saved, binding);
                }
                if (route == P2168InventoryDelivery::kDeferred) return;
                if (route == P2168InventoryDelivery::kRejected) { reject(); return; }
                if (binding) status = ConvertInventory(id, saved->body(), target, native::MakeP975ItemResolvers(binding));
            }
            if (status != P975InventoryStatus::Converted || !send(packet, std::move(target))) reject();
            return;
        }
        if (id == Id::CraftingData || id == Id::UnlockedRecipes) {
            auto pending = std::make_unique<P1001BodyPacket>(packet, std::move(stream.mBuffer));
            const auto& binding = selected.p975_item_binding;
            P975RecipeState::Catalog catalog;
            auto route = RecipeRoute::Rejected;
            {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = recordLocked(); record && binding && record->p975_inventory.binding() == binding) {
                    route = record->p975_recipes.route(id == Id::CraftingData ? RecipeTraffic::Directory : RecipeTraffic::Unlocks,
                                                       pending, catalog);
                }
            }
            if (route == RecipeRoute::Deferred) return;
            if (route != RecipeRoute::Ready) { reject(); return; }
            while (pending) {
                P975RecipeState::Catalog published;
                TranslationCacheAccess::Body shared;
                auto status = P975InventoryStatus::Converted;
                if (pending->getId() == Id::CraftingData) {
                    // Only the first directory is independent of this connection's recipe history.
                    const TranslationCacheAccess recipes{catalog ? nullptr : mTranslationCache.get(),
                        selected.protocol, static_cast<std::uint32_t>(Id::CraftingData), pending->body()};
                    shared = recipes.find(&published);
                    if (!shared) {
                        auto next = catalog ? std::make_shared<P975RecipeCatalog>(*catalog) : std::make_shared<P975RecipeCatalog>();
                        status = ConvertP2225CraftingDataToP975(pending->body(), *binding, target, nullptr, next.get());
                        published = std::move(next);
                        if (status == P975InventoryStatus::Converted && recipes.cache)
                            shared = recipes.remember(target, published, published->retainedBytes());
                    }
                } else {
                    status = ConvertP2225RecipeUnlocksToP975(pending->body(), *catalog, target);
                }
                if (status != P975InventoryStatus::Converted ||
                    !send(*pending, std::move(target), std::move(shared))) { reject(); return; }
                pending.reset();
                std::scoped_lock lock(mIngressMutex);
                auto* record = recordLocked();
                if (!record) return;
                record->p975_recipes.advance(std::move(published), pending, catalog);
            }
            return;
        }
        if (id == Id::PlayerList) {
            std::vector<std::string> groups;
            if (ConvertP2225PlayerListToP975(body, groups) != PlayerListConversionStatus::Converted) { reject(); return; }
            for (auto& group : groups) if (!send(packet, std::move(group))) return;
            return;
        }
        if (id == Id::AvailableCommands) {
            using Status = P975AvailableCommandsConversionStatus;
            if (auto shared = cache.find()) {
                (void)send(packet, {}, std::move(shared));
                return;
            }
            const auto status = ConvertP2225AvailableCommandsToP975(body, target);
            if (status == Status::Converted) {
                auto shared = cache.remember(target);
                (void)send(packet, std::move(target), std::move(shared));
            } else observation.note(getSelf(), 975, wireId,
                status == Status::CapacityExceeded ? "commands_too_large" : "commands_invalid_body");
            return;
        }
        if (id == Id::LeviLaminaRuntimePacket) {
            const auto status = InspectP2168RuntimeRegistration(body);
            if (status == P2168OptionalBootstrapStatus::kOmitted) omit();
            else reject();
            return;
        }
        const P975NativeIdentifierPolicy identifiers{nullptr, [](const void*, P975NativeIdentifierKind kind, std::string_view name) {
            if (kind != P975NativeIdentifierKind::Item) return false;
            const auto* fact = detail::P975CatalogName(name);
            return fact && fact->target_id != 0;
        }};
        if (id == Id::LocatorBarPacket) {
            if (!ValidateP2225LocatorBar(body)) { omit(); return; }
            if (current()) (void)origin.sendCurrent(*this, source, packet, subId, selected);
            return;
        }
        if (ValidateP975NativeBootstrapBody(wireId, body, identifiers) || ValidateP975NativeGameplayBody(wireId, body)) {
            if (current()) (void)origin.sendCurrent(*this, source, packet, subId, selected);
            return;
        }
        const bool reuse = cache.cache && native::CacheLegacyNotification(id, !!selected.p975_item_binding);
        if (auto shared = reuse ? cache.find() : nullptr) {
            (void)send(packet, {}, std::move(shared));
        } else if (ConvertNotification(id, body, target, selected.p975_item_binding, selected.recipientRuntimeId)) {
            auto converted = reuse ? cache.remember(target) : nullptr;
            (void)send(packet, std::move(target), std::move(converted));
        } else if (EssentialP975Notification(id)) reject();
        else omit();
    } catch (...) { reject(); }
}

} // namespace magicstar
#endif
