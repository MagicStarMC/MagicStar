#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/BlockRegistrySnapshot.h"
#include "MagicStar/Native/LegacyPacketObservation.h"
#include "MagicStar/Native/LegacyTranslation.h"
#include "MagicStar/Native/P2225CompatibilityChecks.h"
#include "MagicStar/PacketAdapters/P944/P944Inventory.h"
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/PacketAdapters/P1001/P1001BodyPacket.h"
#include "MagicStar/PacketAdapters/P2168/P2168OptionalBootstrap.h"
#include "MagicStar/PacketAdapters/P924/P924Gameplay.h"
#include "MagicStar/PacketAdapters/P944/P944Actor.h"
#include "MagicStar/PacketAdapters/P944/P944AvailableCommands.h"
#include "MagicStar/PacketAdapters/P2193/P2193GearContent.h"
#include "MagicStar/PacketAdapters/P944/P944Biome.h"
#include "MagicStar/PacketAdapters/P975/P975BlockActor.h"
#include "MagicStar/PacketAdapters/P975/P975Catalogs.h"
#include "MagicStar/PacketAdapters/P944/P944Gameplay.h"
#include "MagicStar/PacketAdapters/P944/P944InitialWorld.h"
#include "MagicStar/PacketAdapters/P944/P944Registry.h"
#include "MagicStar/PacketAdapters/P975/P975ItemStack.h"
#include "MagicStar/PacketAdapters/P975/P975LevelEvent.h"
#include "MagicStar/PacketAdapters/P975/P975NativeBootstrap.h"
#include "MagicStar/PacketAdapters/P975/P975PacketRoutes.h"
#include "MagicStar/PacketAdapters/P975/P975PlayerPresentation.h"
#include "MagicStar/PacketAdapters/P975/P975ResourcePacks.h"
#include "MagicStar/PacketAdapters/P975/P975Sound.h"
#include "MagicStar/PacketAdapters/P975/P975StartGame.h"
#include "MagicStar/PacketAdapters/P944/P944ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P2225/P2225PlayerMovement.h"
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

P944InventoryStatus ConvertInventory(Id id, std::string_view body, std::string& target,
                                     const P944ItemBinding* binding, Legacy924Or944 protocol) {
    switch (id) {
    case Id::InventoryContent:
        return ConvertP2225InventoryContentToP944(body, target, binding, protocol);
    case Id::InventorySlot:
        return ConvertP2225InventorySlotToP944(body, target, binding, protocol);
    case Id::InventoryTransaction:
        return ConvertP2225InventoryTransactionToP944(body, target, binding, protocol);
    default:
        return P944InventoryStatus::Unsupported;
    }
}

bool ConvertStartGame(std::string_view body, StartGamePacket const& packet, std::string& target, Legacy924Or944 protocol) {
    P975StartGameSourceMetadata metadata;
    if (protocol == Legacy924Or944::P924) {
        if (ConvertP2225VanillaStartGameToP924(body, target, metadata,
            native::Sha256Lowercase) != StartGameConversionStatus::Converted) return false;
    } else if (ConvertP2225VanillaStartGameToP944(body, target, metadata,
            native::Sha256Lowercase) != StartGameConversionStatus::Converted) return false;
    detail::StartGameCursor cursor(target);
    const auto uniqueId = cursor.signed64();
    const auto runtimeId = cursor.var64();
    return cursor.valid() && uniqueId == packet.mEntityId.get().rawID && runtimeId == packet.mRuntimeId.get().rawID &&
        metadata.checksum == static_cast<std::uint64_t>(packet.mServerBlockTypeRegistryChecksum) &&
        metadata.hashes == static_cast<bool>(packet.mBlockNetworkIdsAreHashes) &&
        metadata.client_generation == static_cast<bool>(packet.mServerEnabledClientSideGeneration) &&
        metadata.block_properties == packet.mBlockProperties.get().size();
}

template <Legacy924Or944 Protocol>
bool ConvertNotification(Id id, std::string_view body, std::string& target,
                         P944InventoryState::BindingPtr const& binding) {
    using Pack = ResourcePackConversionStatus;
    using Inventory = P944InventoryStatus;
    using Actor = P2225ActorDataConversionStatus;
    using Terrain = P2225ChunkConversionStatus;
    using Movement = PlayerMovementConversionStatus;
    constexpr bool is924 = Protocol == Legacy924Or944::P924;
    constexpr auto project = is924 ? ProjectP2225BlockToP924 : ProjectP2225BlockToP944;
    switch (id) {
    case Id::ResourcePacksInfo: return ConvertP2225ResourcePacksInfoToP975(body, target) == Pack::Converted;
    case Id::ResourcePackStack: return ConvertP2225ResourcePackStackToP975(body, target) == Pack::Converted;
    case Id::ResourcePackDataInfo: return ConvertP2225ResourcePackDataInfoToP975(body, target) == Pack::Converted;
    case Id::ResourcePackChunkData: return ConvertP2225ResourcePackChunkDataToP975(body, target) == Pack::Converted;
    case Id::PlayerEquipment: case Id::MobArmorEquipment:
        return binding && ConvertP2225EquipmentToP944(static_cast<std::uint32_t>(id), body, target, binding.get()) == Inventory::Converted;
    case Id::CreativeContent: return binding && ConvertP2225CreativeCatalog<project>(body, *binding, target) == Inventory::Converted;
    case Id::CompletedUsingItem:
        return ProjectCompletedItemUse(body, target, [&](auto item) {
            return binding ? binding->TargetId(item) : std::nullopt;
        });
    case Id::ItemStackResponse: return convertP2225ItemStackResponseToP1001(body, target, is924 ? 63 : 66) == Inventory::Converted;
    case Id::AvailableCommands: return ConvertP2225AvailableCommandsToP944(body, target) == P975AvailableCommandsConversionStatus::Converted;
    case Id::Text: return ConvertP2225TextToP975(body, target) == P975PresentationStatus::kConverted;
    case Id::PlayerSkin: return ConvertP2225PlayerSkinToP975(body, target) == P975PresentationStatus::kConverted;
    case Id::BiomeDefinitionList: return ConvertP2225ServerBiomesToP944(body, target) == P944BiomeStatus::Converted;
    case Id::PlaySound: return ProjectP2225PlaySoundToP944(body, target);
    case Id::LevelSoundEvent: return ProjectP2225LevelSoundToP944<Protocol>(body, target);
    case Id::LevelEvent: return ConvertP2225LevelEventForLegacy<project>(body, target) == P975LevelEventStatus::Converted;
    case Id::TileEvent: return ConvertP2225BlockEventToP975(body, target) == P975LevelEventStatus::Converted;
    case Id::LevelEventGeneric: return ConvertP2225LevelEventGenericToP975(body, target) == P975LevelEventStatus::Converted;
    case Id::BlockActorData: return ConvertP2225BlockActorDataToP975(body, target) == P975BlockActorStatus::kConverted;
    case Id::AddPlayer: case Id::AddActor: case Id::AddItemActor: case Id::SetActorData:
        return ConvertP2225ActorToP944<Protocol>(static_cast<std::uint32_t>(id), body, target, binding.get()) == Actor::Converted;
    case Id::ActorEvent: return ProjectP2225ActorEventToP944(body, target, binding.get());
    case Id::AvailableActorIDList: {
        detail::StartGameCursor cursor(body);
        if (!detail::ReadNetworkNbtCompound(cursor) || !cursor.finished()) return false;
        target.assign(detail::kP944ActorDirectory, sizeof(detail::kP944ActorDirectory) - 1);
        return true;
    }
    case Id::Animate: return ConvertP2225AnimateToP975(body, target) == AnimateConversionStatus::Converted;
    case Id::UpdateAbilitiesPacket: return ConvertP2225UpdateAbilitiesToP975(body, target) == Actor::Converted;
    case Id::FullChunkData: return (is924 ? ConvertP2225LevelChunkToP924(body, target) : ConvertP2225LevelChunkToP944(body, target)) == Terrain::Converted;
    case Id::SubChunkPacket: return (is924 ? ConvertP2225SubChunkToP924(body, target) : ConvertP2225SubChunkToP944(body, target)) == Terrain::Converted;
    case Id::UpdateBlock: case Id::UpdateBlockSynced: case Id::UpdateSubChunkBlocks:
        return (is924 ? ConvertP2225BlockUpdateToP924(static_cast<std::uint32_t>(id), body, target)
                      : ConvertP2225BlockUpdateToP944(static_cast<std::uint32_t>(id), body, target)) == Terrain::Converted;
    case Id::MovePlayer: return convertP2225MovePlayerToP1001(body, target) == Movement::Converted;
    case Id::MoveDeltaActor: return convertP2225MoveActorDeltaToP1001(body, target) == Movement::Converted;
    case Id::DimensionDataPacket: return ConvertP2225DimensionDataToP944(body, target) == P944DimensionStatus::Converted;
    default: return false;
    }
}

bool EssentialP944Notification(Id id) {
    switch (id) {
    case Id::StartGame: case Id::ServerToClientHandshake: case Id::ResourcePacksInfo:
    case Id::ResourcePackStack: case Id::ResourcePackDataInfo: case Id::ResourcePackChunkData:
    case Id::ItemRegistryPacket: case Id::InventoryContent: case Id::InventorySlot:
    case Id::InventoryTransaction: case Id::CreativeContent: case Id::ItemStackResponse:
    case Id::PlayerList: case Id::BiomeDefinitionList: case Id::DimensionDataPacket: case Id::AvailableActorIDList:
    case Id::FullChunkData: case Id::SubChunkPacket: case Id::ClientCacheMissResponsePacket:
        return true;
    default: return false;
    }
}
} // namespace

namespace {
bool ValidateBootstrap(ll::mod::NativeMod& mod, Legacy924Or944 protocol) {
    try {
        auto level = ll::service::getLevel();
        if (!level || level->getLevelData().getBaseGameVersion().mSemVersion->asString() != "*") return false;
        native::NativeBlockRegistryFailure failure;
        const auto snapshot = native::collectNativeBlockRegistry(*level, failure);
        if (!snapshot || snapshot->states.size() != detail::kP944BlockProjectionRows.size()) return false;
        for (const auto& state : snapshot->states) {
            const auto* row = FindBlockProjectionRow(detail::kP944BlockProjectionRows, state.networkId);
            const auto project = protocol == Legacy924Or944::P924 ? ProjectP2225TerrainToP924 : ProjectP2225TerrainToP944;
            if (!row || row->sourceHash != state.rawHash || !project(state.networkId)) return false;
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
        if (roundtrip.mBuffer != source.mBuffer || !ConvertStartGame(source.mBuffer, start, target, protocol)) return false;
        mod.getLogger().info("MagicStar p{}_bootstrap stage=native_contracts_verified states={}",
                             protocol == Legacy924Or944::P924 ? 924 : 944, snapshot->states.size());
        return true;
    } catch (...) { return false; }
}
} // namespace

bool native::validateP2225ToP944Bootstrap(ll::mod::NativeMod& mod) {
    return ValidateBootstrap(mod, Legacy924Or944::P944);
}

bool native::validateP2225ToP924Bootstrap(ll::mod::NativeMod& mod) {
    return ValidateBootstrap(mod, Legacy924Or944::P924);
}

void MagicStar::SendP944Packet(NetworkIdentifier const& source, Packet const& packet, SubClientId subId,
                              LatestConnectionSelection const& selected, native::PacketSend const& origin) {
    const auto id = packet.getId();
    const bool is924 = selected.protocol == 924;
    const auto protocol = is924 ? Legacy924Or944::P924 : Legacy924Or944::P944;
    const auto wireId = static_cast<std::uint32_t>(id);
    static native::LegacyPacketObservation observation;
    const auto omit = [&] { observation.note(getSelf(), selected.protocol, wireId, "notification_omitted"); };
    const auto reject = [&] { rejectLatestStartGame(source, subId, selected); };
    const auto current = [&] { return IsCurrentLegacyWorldSelection(source, selected); };
    const auto recordLocked = [&] { return FindLegacyWorldRecord(selected.connection_identity, selected); };
    if (subId != SubClientId::PrimaryClient || packet.mSenderSubId != SubClientId::PrimaryClient ||
        selected.disposition != LatestStartGameDisposition::Convert || !current()) return;
    if (selected.p944_item_binding && selected.p944_item_binding->target() != protocol) { reject(); return; }
    // 337 has a different voxel shape grammar; never send the 944+ body to 924.
    if (OmitP975ServerPacket(wireId) || (is924 && (IsP944OnlyPacket(wireId) || wireId == 337))) { omit(); return; }

    try {
        native::LegacyPacketBodyStream packetStream(id, mTranslationCache.get());
        auto& stream = packetStream.stream();
        const auto send = [&](Packet const& original, std::string target, TranslationCacheAccess::Body shared = {}) {
            if (!current()) return false;
            if (shared) {
                const P1001BodyPacket converted(std::move(shared), original);
                origin(source, converted, subId);
            } else {
                const P1001BodyPacket converted(original, std::move(target));
                origin(source, converted, subId);
            }
            return true;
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
            const auto& binding = selected.p944_item_binding;
            const bool valid = binding && (id == Id::UpdateEquip ? ValidateLegacyUpdateEquip(body, *binding) :
                (is924 ? ValidateLegacyUpdateTrade<ProjectP2225BlockToP924>(body, *binding)
                       : ValidateLegacyUpdateTrade<ProjectP2225BlockToP944>(body, *binding)));
            if (valid) {
                if (current()) origin(source, packet, subId);
            } else omit();
            return;
        }
        if (id == Id::StartGame) {
            const auto& start = static_cast<StartGamePacket const&>(packet);
            if (!ConvertStartGame(body, start, target, protocol)) { reject(); return; }
            const P2168StartGameIdentity identity{start.mRuntimeId.get().rawID, start.mEntityId.get().rawID};
            switch (ReserveP2168StartGame(source, selected, identity)) {
            case P2168StartGameSend::Reserved:
                if (send(packet, std::move(target))) CompleteP2168StartGame(source, selected, identity);
                else reject();
                break;
            case P2168StartGameSend::Rejected: reject(); break;
            case P2168StartGameSend::Coalesced: break;
            }
            return;
        }
        if (id == Id::ItemRegistryPacket) {
            P944PreparedItemRegistry prepared;
            auto shared = cache.find(&prepared.binding);
            if (!shared) {
                if (PrepareP944ItemRegistry(body, native::Sha256Lowercase, prepared, protocol) != P944RegistryStatus::Converted) {
                    reject(); return;
                }
                shared = cache.remember(prepared.body, prepared.binding,
                    sizeof(P944ItemBinding) + 2 * prepared.binding->size() * sizeof(void*));
            }
            bool reserved = false;
            {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = recordLocked()) reserved = record->p944_inventory.beginRegistrySend();
            }
            if (!reserved || !send(packet, std::move(prepared.body), std::move(shared))) { reject(); return; }
            for (;;) {
                P944InventoryState::RegistrySendStep step = P944InventoryState::Rejected{};
                {
                    std::scoped_lock lock(mIngressMutex);
                    if (auto* record = recordLocked()) step = record->p944_inventory.advanceRegistrySend(prepared.binding);
                }
                if (std::holds_alternative<P944InventoryState::Published>(step)) return;
                const auto* batch = std::get_if<P944InventoryState::Batch>(&step);
                if (!batch) { reject(); return; }
                for (const auto& pending : *batch) {
                    if (ConvertInventory(pending->getId(), pending->body(), target, prepared.binding.get(), protocol) != P944InventoryStatus::Converted ||
                        !send(*pending, std::move(target))) { reject(); return; }
                }
            }
        }
        if (id == Id::InventoryContent || id == Id::InventorySlot || id == Id::InventoryTransaction) {
            auto binding = selected.p944_item_binding;
            auto status = ConvertInventory(id, body, target, binding.get(), protocol);
            if (!binding) {
                auto saved = std::make_unique<P1001BodyPacket>(packet, std::move(stream.mBuffer));
                auto route = P2168InventoryDelivery::kRejected;
                {
                    std::scoped_lock lock(mIngressMutex);
                    if (auto* record = recordLocked()) route = record->p944_inventory.route(status, saved, binding);
                }
                if (route == P2168InventoryDelivery::kDeferred) return;
                if (route == P2168InventoryDelivery::kRejected) { reject(); return; }
                if (binding) status = ConvertInventory(id, saved->body(), target, binding.get(), protocol);
            }
            if (status != P944InventoryStatus::Converted || !send(packet, std::move(target))) reject();
            return;
        }
        if (id == Id::CraftingData || id == Id::UnlockedRecipes) {
            auto pending = std::make_unique<P1001BodyPacket>(packet, std::move(stream.mBuffer));
            const auto& binding = selected.p944_item_binding;
            P975RecipeState::Catalog catalog;
            auto route = RecipeRoute::Rejected;
            {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = recordLocked(); record && binding && record->p944_inventory.binding() == binding) {
                    route = record->p944_recipes.route(id == Id::CraftingData ? RecipeTraffic::Directory : RecipeTraffic::Unlocks,
                                                       pending, catalog);
                }
            }
            if (route == RecipeRoute::Deferred) return;
            if (route != RecipeRoute::Ready) { reject(); return; }
            while (pending) {
                P975RecipeState::Catalog published;
                TranslationCacheAccess::Body shared;
                auto status = P944InventoryStatus::Converted;
                if (pending->getId() == Id::CraftingData) {
                    const TranslationCacheAccess recipes{catalog ? nullptr : mTranslationCache.get(),
                        selected.protocol, static_cast<std::uint32_t>(Id::CraftingData), pending->body()};
                    shared = recipes.find(&published);
                    if (!shared) {
                        auto next = catalog ? std::make_shared<P975RecipeCatalog>(*catalog) : std::make_shared<P975RecipeCatalog>();
                        status = is924 ? ConvertP2225CraftingCatalog<ProjectP2225BlockToP924>(pending->body(), *binding, target, nullptr, next.get())
                                       : ConvertP2225CraftingCatalog<ProjectP2225BlockToP944>(pending->body(), *binding, target, nullptr, next.get());
                        published = std::move(next);
                        if (status == P944InventoryStatus::Converted && recipes.cache)
                            shared = recipes.remember(target, published, published->retainedBytes());
                    }
                } else {
                    status = ConvertP2225RecipeUnlocksToP975(pending->body(), *catalog, target);
                }
                if (status != P944InventoryStatus::Converted ||
                    !send(*pending, std::move(target), std::move(shared))) { reject(); return; }
                pending.reset();
                std::scoped_lock lock(mIngressMutex);
                auto* record = recordLocked();
                if (!record) return;
                record->p944_recipes.advance(std::move(published), pending, catalog);
            }
            return;
        }
        if (id == Id::PlayerList) {
            std::vector<std::string> groups;
            if (ConvertP2225PlayerListToP975(body, groups) != PlayerListConversionStatus::Converted) { reject(); return; }
            for (auto& group : groups) if (!send(packet, std::move(group))) return;
            return;
        }
        if (id == Id::LeviLaminaRuntimePacket) {
            const auto status = InspectP2168RuntimeRegistration(body);
            if (status == P2168OptionalBootstrapStatus::kOmitted) omit();
            else reject();
            return;
        }
        const P975NativeIdentifierPolicy identifiers{selected.p944_item_binding.get(), [](const void* context, P975NativeIdentifierKind kind, std::string_view name) {
            return context && kind == P975NativeIdentifierKind::Item && static_cast<const P944ItemBinding*>(context)->ContainsName(name);
        }};
        if (is924 && (wireId == 26 || wireId == 36 || wireId == 43 || wireId == 46 || wireId == 56 ||
                      wireId == 86 || wireId == 303)) {
            if (ConvertP2225PositionPacketToP924(wireId, body, target)) (void)send(packet, std::move(target));
            else omit();
        } else if (wireId != 119 && wireId != 27 && wireId != 300 &&
            (ValidateP975NativeBootstrapBody(wireId, body, identifiers) || ValidateP975NativeGameplayBody(wireId, body))) {
            if (current()) origin(source, packet, subId);
        } else {
            const bool reuse = cache.cache && native::CacheLegacyNotification(id, !!selected.p944_item_binding);
            if (auto shared = reuse ? cache.find() : nullptr) {
                (void)send(packet, {}, std::move(shared));
            } else if (is924 ? ConvertNotification<Legacy924Or944::P924>(id, body, target, selected.p944_item_binding)
                             : ConvertNotification<Legacy924Or944::P944>(id, body, target, selected.p944_item_binding)) {
                auto converted = reuse ? cache.remember(target) : nullptr;
                (void)send(packet, std::move(target), std::move(converted));
            } else if (EssentialP944Notification(id)) reject();
            else omit();
        }
    } catch (...) { reject(); }
}

} // namespace magicstar
#endif
