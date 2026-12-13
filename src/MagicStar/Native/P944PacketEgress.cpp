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
#include "MagicStar/PacketAdapters/P121/P121Actor.h"
#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/PacketAdapters/P121/P898EnchantOptions.h"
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
#include "mc/network/packet/ItemData.h"
#include "mc/network/packet/ItemRegistryPacket.h"
#include "mc/network/packet/PlayerListPacket.h"
#include "mc/network/packet/StartGamePacket.h"
#include "mc/world/actor/player/PlayerListEntry.h"
#include "mc/world/item/registry/ItemRegistryRef.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/block/definition/ServerBlockProperty.h"
#include "mc/world/level/storage/LevelData.h"

#include <span>
#include <variant>

namespace magicstar {
namespace {
using namespace packet_adapters;
using Id = MinecraftPacketIds;

// Cereal stops before writing UwpDeprecated. Serialize a private copy and
// restore only those entries for UWP-capable recipients, including mixed broadcasts.
PlayerListConversionStatus ConvertP121UwpRoster(PlayerListPacket const& packet,
                                              std::vector<std::string>& groups) {
    using Add = PlayerListPacketPayload::AddEntry;
    static_assert(int(BuildPlatform::UwpDeprecated) == 7 && int(BuildPlatform::Win32) == 8);
    const auto& entries = packet.mEntries.get();
    if (entries.size() > 1000) return PlayerListConversionStatus::Malformed;
    std::vector<std::uint32_t> uwp;
    for (std::uint32_t i = 0; i < entries.size(); ++i) {
        const auto* add = std::get_if<Add>(&entries[i]);
        if (add && add->mBuildPlatform == BuildPlatform::UwpDeprecated) uwp.push_back(i);
    }
    BinaryStream body;
    if (uwp.empty()) {
        packet.write(body);
    } else {
        auto copy = MinecraftPackets::createPacket(Id::PlayerList);
        if (!copy || copy->getId() != Id::PlayerList) return PlayerListConversionStatus::Malformed;
        auto& roster = static_cast<PlayerListPacket&>(*copy);
        roster.setSerializationMode(packet.getSerializationMode());
        auto& projected = roster.mEntries.get();
        projected = std::vector<PlayerListPacketPayload::Entry>(entries);
        for (auto i : uwp) std::get<Add>(projected[i]).mBuildPlatform = BuildPlatform::Win32;
        roster.write(body);
    }
    return ConvertP2225PlayerListToP975(body.mBuffer, groups, LegacyPlayerListColour::Present, uwp);
}

bool ValidateP121UwpRoster() {
    using Add = PlayerListPacketPayload::AddEntry;
    using Remove = PlayerListPacketPayload::RemoveEntry;
    try {
        auto native = MinecraftPackets::createPacket(Id::PlayerList);
        if (!native || native->getId() != Id::PlayerList) return false;
        auto& packet = static_cast<PlayerListPacket&>(*native);
        auto& entries = packet.mEntries.get();
        PlayerListEntry player;
        player.mSkin = SerializedSkinRef::createTrustedDefaultSerializedSkin();
        player.mBuildPlatform = BuildPlatform::Win32;
        player.mName.get() = "Fixture";
        player.mPlatformOnlineId.get() = "local";
        entries.emplace_back(std::in_place_type<Add>, player);
        std::get<Add>(entries.front()).mPlayFabId.get() = "fixture";
        entries.emplace_back(std::in_place_type<Add>, player);
        auto& remove = std::get<Remove>(entries.emplace_back(std::in_place_type<Remove>));
        remove.mAction = PlayerListPacketType::Remove;
        remove.mUUID = player.mUUID;
        entries.emplace_back(std::in_place_type<Add>, player);
        std::vector<std::string> expected, actual;
        if (ConvertP121UwpRoster(packet, expected) != PlayerListConversionStatus::Converted || expected.size() != 3)
            return false;
        // Each add run starts with a projected player. The adjacent Win32 entry must be byte-identical.
        for (auto group : {0, 2}) {
            detail::P2225RosterCursor cursor(expected[group]);
            if (cursor.byte() != 0 || cursor.var32() != (group == 0 ? 2U : 1U)) return false;
            (void)cursor.take(16);
            (void)cursor.var<std::uint64_t>();
            for (int i = 0; i < 3; ++i) (void)cursor.slice();
            const auto offset = cursor.offset();
            if (cursor.fixed32() != 8 || !cursor.valid()) return false;
            expected[group][offset] = 7;
        }
        for (auto index : {0, 3}) std::get<Add>(entries[index]).mBuildPlatform = BuildPlatform::UwpDeprecated;
        return ConvertP121UwpRoster(packet, actual) == PlayerListConversionStatus::Converted && actual == expected &&
               std::get<Add>(entries[0]).mBuildPlatform == BuildPlatform::UwpDeprecated &&
               std::get<Add>(entries[1]).mBuildPlatform == BuildPlatform::Win32 &&
               std::get<Add>(entries[3]).mBuildPlatform == BuildPlatform::UwpDeprecated;
    } catch (...) { return false; }
}

P944InventoryStatus ConvertInventory(Id id, std::string_view body, std::string& target,
                                     const P944ItemBinding* binding, Legacy924Or944 layout, int protocol) {
    switch (id) {
    case Id::InventoryContent:
        return ConvertP2225InventoryContentToP944(body, target, binding, layout, protocol);
    case Id::InventorySlot:
        return ConvertP2225InventorySlotToP944(body, target, binding, layout, protocol);
    case Id::InventoryTransaction:
        return ConvertP2225InventoryTransactionToP944(body, target, binding, layout);
    default:
        return P944InventoryStatus::Unsupported;
    }
}

std::optional<std::string> SerializeNativeItemRegistry(Level const& level) {
    const auto packet = MinecraftPackets::createPacket(Id::ItemRegistryPacket);
    if (!packet) return std::nullopt;
    auto& registry = static_cast<ItemRegistryPacket&>(*packet);
    registry.mItems.get() = ItemData::fromItemRegistry(level.getItemRegistry());
    BinaryStream stream;
    registry.write(stream);
    return std::move(stream.mBuffer);
}

bool PrepareEmbeddedRegistry(int protocol, std::string_view source, std::string& target,
                             P944InventoryState::BindingPtr& binding) {
    const auto* delta = detail::FindP121RegistryDelta(protocol);
    P944PreparedItemRegistry prepared;
    if (!delta || PrepareP944ItemRegistry(source, native::Sha256Lowercase, prepared,
            Legacy924Or944::P924, protocol) != P944RegistryStatus::Converted ||
        BuildP121EmbeddedItemRegistry(prepared.body, target, delta->componentBasedItems) != ItemRegistryStatus::Converted)
        return false;
    binding = std::move(prepared.binding);
    return true;
}

bool ConvertStartGame(std::string_view body, StartGamePacket const& packet, std::string& target, int protocol,
                      std::string_view embeddedItems = {}) {
    P975StartGameSourceMetadata metadata;
    const auto status = protocol == 924 ? ConvertP2225VanillaStartGameToP924(body, target, metadata, native::Sha256Lowercase) :
        protocol == 944 ? ConvertP2225VanillaStartGameToP944(body, target, metadata, native::Sha256Lowercase) :
        ConvertP2225VanillaStartGameToP121(body, target, metadata, protocol, native::Sha256Lowercase, embeddedItems);
    if (status != StartGameConversionStatus::Converted) return false;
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
                         P944InventoryState::BindingPtr const& binding, int protocol) {
    using Pack = ResourcePackConversionStatus;
    using Inventory = P944InventoryStatus;
    using Actor = P2225ActorDataConversionStatus;
    using Terrain = P2225ChunkConversionStatus;
    using Movement = PlayerMovementConversionStatus;
    constexpr bool is924 = Protocol == Legacy924Or944::P924;
    const auto project = SelectLegacyBlockProjector(protocol);
    const bool p121 = P121ReadinessBit(protocol) != 0;
    switch (id) {
    case Id::ResourcePacksInfo:
        return (p121 ? ConvertP2225ResourcePacksInfoToP121(protocol, body, target)
                     : ConvertP2225ResourcePacksInfoToP975(body, target)) == Pack::Converted;
    case Id::ResourcePackStack:
        return (p121 ? ConvertP2225ResourcePackStackToP121(protocol, body, target)
                     : ConvertP2225ResourcePackStackToP975(body, target)) == Pack::Converted;
    case Id::ResourcePackDataInfo: return ConvertP2225ResourcePackDataInfoToP975(body, target) == Pack::Converted;
    case Id::ResourcePackChunkData: return ConvertP2225ResourcePackChunkDataToP975(body, target) == Pack::Converted;
    case Id::PlayerEquipment: case Id::MobArmorEquipment:
        return binding && ConvertP2225EquipmentToP944(static_cast<std::uint32_t>(id), body, target, binding.get(), protocol) == Inventory::Converted;
    case Id::CreativeContent:
        return binding && (P121EmbedsItemRegistry(protocol) ? ConvertP2225CreativeCatalogToEarlyP121(body, *binding, target, project)
            : ConvertP2225CreativeCatalog(body, *binding, target, project)) == Inventory::Converted;
    case Id::CompletedUsingItem:
        return ProjectCompletedItemUse(body, target, [&](auto item) {
            return binding ? binding->TargetId(item) : std::nullopt;
        });
    case Id::ItemStackResponse:
        return (P121EmbedsItemRegistry(protocol) ? ConvertP2225ItemStackResponseToEarlyP121(protocol, body, target)
            : convertP2225ItemStackResponseToP1001(body, target, is924 ? 63 : 66)) == Inventory::Converted;
    case Id::PlayerEnchantOptions: return ConvertP2225EnchantOptionsToP898(protocol, body, target);
    case Id::AvailableCommands:
        return (p121 ? ConvertP2225AvailableCommandsToP121(protocol, body, target) :
            ConvertP2225AvailableCommandsToP944(body, target)) == P975AvailableCommandsConversionStatus::Converted;
    case Id::Text:
        return p121 ? ConvertP2225TextToP121(protocol, body, target) :
            ConvertP2225TextToP975(body, target) == P975PresentationStatus::kConverted;
    case Id::PlayerSkin: return ConvertP2225PlayerSkinToP975(body, target) == P975PresentationStatus::kConverted;
    case Id::BiomeDefinitionList:
        return (p121 ? ConvertP2225ServerBiomesToP121(protocol, body, target)
                                           : ConvertP2225ServerBiomesToP944(body, target)) == P944BiomeStatus::Converted;
    case Id::PlaySound: return ProjectP2225PlaySoundToP944(body, target);
    case Id::LevelSoundEvent: return ProjectP2225LevelSoundToP944<Protocol>(body, target, protocol);
    case Id::LevelEvent:
        return ConvertP2225LevelEventForLegacy(body, target, project) == P975LevelEventStatus::Converted;
    case Id::TileEvent: return ConvertP2225BlockEventToP975(body, target) == P975LevelEventStatus::Converted;
    case Id::LevelEventGeneric: return ConvertP2225LevelEventGenericToP975(body, target) == P975LevelEventStatus::Converted;
    case Id::BlockActorData: return ConvertP2225BlockActorDataToP975(body, target) == P975BlockActorStatus::kConverted;
    case Id::AddPlayer: case Id::AddActor: case Id::AddItemActor: case Id::SetActorData:
        return ConvertP2225ActorToP944<Protocol>(static_cast<std::uint32_t>(id), body, target, binding.get(), protocol) ==
            Actor::Converted;
    case Id::ActorEvent: return ProjectP2225ActorEventToP944(body, target, binding.get());
    case Id::AvailableActorIDList: {
        detail::StartGameCursor cursor(body);
        if (!detail::ReadNetworkNbtCompound(cursor) || !cursor.finished()) return false;
        if (p121) return BuildP121ActorDirectory(protocol, target);
        target.assign(detail::kP944ActorDirectory, sizeof(detail::kP944ActorDirectory) - 1);
        return true;
    }
    case Id::Animate:
        return p121 && protocol < 898 ? ConvertP2225AnimateToP121(protocol, body, target) :
            ConvertP2225AnimateToP975(body, target) == AnimateConversionStatus::Converted;
    case Id::UpdateAbilitiesPacket: return ConvertP2225UpdateAbilitiesToP121(protocol, body, target) == Actor::Converted;
    case Id::FullChunkData:
        return (p121 ? ConvertP2225LevelChunkToP121(protocol, body, target) :
                is924 ? ConvertP2225LevelChunkToP924(body, target) : ConvertP2225LevelChunkToP944(body, target)) == Terrain::Converted;
    case Id::SubChunkPacket:
        return (p121 ? ConvertP2225SubChunkToP121(protocol, body, target) :
                is924 ? ConvertP2225SubChunkToP924(body, target) : ConvertP2225SubChunkToP944(body, target)) == Terrain::Converted;
    case Id::UpdateBlock: case Id::UpdateBlockSynced: case Id::UpdateSubChunkBlocks:
        return (p121 ? ConvertP2225BlockUpdateToP121(protocol, static_cast<std::uint32_t>(id), body, target) :
                is924 ? ConvertP2225BlockUpdateToP924(static_cast<std::uint32_t>(id), body, target)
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
unsigned ValidateBootstraps(ll::mod::NativeMod& mod, std::span<const int> protocols) {
    try {
        auto level = ll::service::getLevel();
        if (!level || level->getLevelData().getBaseGameVersion().mSemVersion->asString() != "*") return false;
        native::NativeBlockRegistryFailure failure;
        const auto snapshot = native::collectNativeBlockRegistry(*level, failure);
        if (!snapshot || snapshot->states.size() != detail::kP944BlockProjectionRows.size()) return false;
        const auto project = protocols.front() == 944 ? ProjectP2225TerrainToP944 : ProjectP2225TerrainToP924;
        std::array<bool, kP121SupportedProtocols.size()> terrainReady;
        terrainReady.fill(true);
        for (const auto& state : snapshot->states) {
            const auto* row = FindBlockProjectionRow(detail::kP944BlockProjectionRows, state.networkId);
            if (!row || row->sourceHash != state.rawHash || !project(state.networkId)) return false;
        }
        for (unsigned i = 0; i < protocols.size(); ++i) {
            const auto protocol = protocols[i];
            if (protocol > 827 || !P121ReadinessBit(protocol)) continue;
            const auto* delta = detail::FindP121RegistryDelta(protocol);
            const auto earlier = std::find_if(protocols.begin(), protocols.begin() + i, [&](auto other) {
                const auto* otherDelta = detail::FindP121RegistryDelta(other);
                return delta && otherDelta && delta->addedBlocks.data() == otherDelta->addedBlocks.data() &&
                       delta->removedBlocks.data() == otherDelta->removedBlocks.data();
            });
            terrainReady[i] = earlier != protocols.begin() + i ? terrainReady[earlier - protocols.begin()] :
                delta && std::ranges::all_of(snapshot->states, [&](const auto& state) {
                    return ProjectP2225TerrainToP121(state.networkId, *delta).has_value();
                });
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
        if (roundtrip.mBuffer != source.mBuffer) return 0;
        const auto nativeRegistry = std::ranges::any_of(protocols, P121EmbedsItemRegistry)
            ? SerializeNativeItemRegistry(*level) : std::nullopt;
        unsigned ready = 0;
        for (unsigned i = 0; i < protocols.size(); ++i) {
            const int protocol = protocols[i];
            std::string target;
            std::string embeddedItems;
            P944InventoryState::BindingPtr binding;
            if (P121EmbedsItemRegistry(protocol) &&
                (!nativeRegistry || !PrepareEmbeddedRegistry(protocol, *nativeRegistry, embeddedItems, binding))) continue;
            if (!terrainReady[i] || !ConvertStartGame(source.mBuffer, start, target, protocol, embeddedItems) ||
                (P121ReadinessBit(protocol) && !BuildP121ActorDirectory(protocol, target))) continue;
            ready |= 1U << i;
            mod.getLogger().info("MagicStar p{}_bootstrap stage=native_contracts_verified states={}",
                                 protocol, snapshot->states.size());
        }
        return ready;
    } catch (...) { return false; }
}
} // namespace

bool native::validateP2225ToP944Bootstrap(ll::mod::NativeMod& mod) {
    return ValidateBootstraps(mod, std::array{944}) != 0;
}

bool native::validateP2225ToP924Bootstrap(ll::mod::NativeMod& mod) {
    return ValidateBootstraps(mod, std::array{924}) != 0;
}

unsigned native::validateP2225ToP121Bootstrap(ll::mod::NativeMod& mod) {
    auto ready = ValidateBootstraps(mod, kP121SupportedProtocols);
    if (ready & kP121UwpProtocols) {
        if (!ValidateP121UwpRoster()) {
            ready &= ~kP121UwpProtocols;
            mod.getLogger().warn("MagicStar p121_uwp stage=roster_projection_rejected");
        } else {
            mod.getLogger().info("MagicStar p121_uwp stage=roster_projection_verified");
        }
    }
    if ((ready & (P121ReadinessBit(685) | P121ReadinessBit(686))) && !validateP2225LoadingEnd(mod))
        ready &= ~(P121ReadinessBit(685) | P121ReadinessBit(686));
    return ready;
}

void MagicStar::SendP944Packet(NetworkIdentifier const& source, Packet const& packet, SubClientId subId,
                              LatestConnectionSelection const& selected, native::PacketSend const& origin) {
    const auto id = packet.getId();
    const bool is924 = selected.protocol != 944;
    const auto protocol = is924 ? Legacy924Or944::P924 : Legacy924Or944::P944;
    const auto wireId = static_cast<std::uint32_t>(id);
    const bool p121 = P121ReadinessBit(selected.protocol) != 0;
    const bool before898 = p121 && selected.protocol < 898;
    const bool earlyP121 = p121 && selected.protocol <= 819;
    const bool embedsItemRegistry = P121EmbedsItemRegistry(selected.protocol);
    static native::LegacyPacketObservation observation;
    const auto omit = [&] { observation.note(getSelf(), selected.protocol, wireId, "notification_omitted"); };
    const auto reject = [&] { rejectLatestStartGame(source, subId, selected); };
    const auto current = [&] { return IsCurrentLegacyWorldSelection(source, selected); };
    const auto recordLocked = [&] { return FindLegacyWorldRecord(selected.connection_identity, selected); };
    if (subId != SubClientId::PrimaryClient || packet.mSenderSubId != SubClientId::PrimaryClient ||
        selected.disposition != LatestStartGameDisposition::Convert || !current()) return;
    if (selected.p944_item_binding && selected.p944_item_binding->protocol() != selected.protocol) { reject(); return; }
    // 337 has a different voxel shape grammar; never send the 944+ body to 924.
    if (OmitP975ServerPacket(wireId) || (is924 && (IsP944OnlyPacket(wireId) || wireId == 337)) ||
        IsUnavailableEarlyP121Packet(selected.protocol, wireId)) { omit(); return; }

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
        const auto publishRegistry = [&](P944InventoryState::BindingPtr const& binding) {
            for (;;) {
                P944InventoryState::RegistrySendStep step = P944InventoryState::Rejected{};
                {
                    std::scoped_lock lock(mIngressMutex);
                    if (auto* record = recordLocked()) step = record->p944_inventory.advanceRegistrySend(binding);
                }
                if (std::holds_alternative<P944InventoryState::Published>(step)) return true;
                const auto* batch = std::get_if<P944InventoryState::Batch>(&step);
                if (!batch) return false;
                for (const auto& pending : *batch) {
                    std::string converted;
                    if (ConvertInventory(pending->getId(), pending->body(), converted, binding.get(), protocol, selected.protocol) !=
                            P944InventoryStatus::Converted || !send(*pending, std::move(converted))) return false;
                }
            }
        };
        if (id == Id::SubChunkPacket && mTranslationCache) {
            if (auto shared = native::findNativeSubChunkTranslation(*mTranslationCache, selected.protocol, packet,
                                                                   stream)) {
                (void)send(packet, {}, std::move(shared));
                return;
            }
        }
        if (id == Id::PlayerList) {
            std::vector<std::string> groups;
            const auto convert = [&] {
                if (SupportsP121Uwp(selected.protocol))
                    return ConvertP121UwpRoster(static_cast<PlayerListPacket const&>(packet), groups);
                packet.write(stream);
                const auto colour = earlyP121 && selected.protocol < 800 ?
                    LegacyPlayerListColour::Absent : LegacyPlayerListColour::Present;
                return ConvertP2225PlayerListToP975(stream.mBuffer, groups, colour);
            };
            if (convert() != PlayerListConversionStatus::Converted) { reject(); return; }
            for (auto& group : groups) if (!send(packet, std::move(group))) return;
            return;
        }
        packet.write(stream);
        const auto body = std::string_view(stream.mBuffer);
        const TranslationCacheAccess cache{mTranslationCache.get(), selected.protocol, wireId, body};
        std::string target;
        if (id == Id::UpdateEquip || id == Id::UpdateTrade) {
            const auto& binding = selected.p944_item_binding;
            const bool valid = binding && (id == Id::UpdateEquip ? ValidateLegacyUpdateEquip(body, *binding) :
                ValidateLegacyUpdateTrade(body, *binding, SelectLegacyBlockProjector(selected.protocol)));
            if (valid) {
                if (current()) origin(source, packet, subId);
            } else omit();
            return;
        }
        if (id == Id::StartGame) {
            const auto& start = static_cast<StartGamePacket const&>(packet);
            std::string embeddedItems;
            P944InventoryState::BindingPtr embeddedBinding;
            if (embedsItemRegistry) {
                const auto level = ll::service::getLevel();
                const auto registry = level ? SerializeNativeItemRegistry(*level) : std::nullopt;
                if (!registry || !PrepareEmbeddedRegistry(selected.protocol, *registry, embeddedItems, embeddedBinding)) {
                    reject(); return;
                }
            }
            if (!ConvertStartGame(body, start, target, selected.protocol, embeddedItems)) { reject(); return; }
            const P2168StartGameIdentity identity{start.mRuntimeId.get().rawID, start.mEntityId.get().rawID};
            switch (ReserveP2168StartGame(source, selected, identity)) {
            case P2168StartGameSend::Reserved: {
                bool publishEmbedded = false;
                if (embeddedBinding) {
                    std::scoped_lock lock(mIngressMutex);
                    const auto record = recordLocked();
                    if (!record) return;
                    if (!record->p944_inventory.ready())
                        publishEmbedded = record->p944_inventory.beginRegistrySend();
                    if (!publishEmbedded && !record->p944_inventory.ready()) embeddedBinding.reset();
                }
                if ((embedsItemRegistry && !embeddedBinding) || !send(packet, std::move(target)) ||
                    (publishEmbedded && !publishRegistry(embeddedBinding))) { reject(); return; }
                CompleteP2168StartGame(source, selected, identity);
                break;
            }
            case P2168StartGameSend::Rejected: reject(); break;
            case P2168StartGameSend::Coalesced: break;
            }
            return;
        }
        if (id == Id::ItemRegistryPacket) {
            if (embedsItemRegistry) {
                // These clients received the list in StartGame; ID 162 was an optional component packet.
                if (native::Sha256Lowercase(body) != detail::kP944NativeItemRegistrySha256) reject();
                return;
            }
            P944PreparedItemRegistry prepared;
            auto shared = cache.find(&prepared.binding);
            if (!shared) {
                if (PrepareP944ItemRegistry(body, native::Sha256Lowercase, prepared, protocol, selected.protocol) !=
                    P944RegistryStatus::Converted) {
                    reject(); return;
                }
                shared = cache.remember(prepared.body, prepared.binding, sizeof(P944ItemBinding));
            }
            bool reserved = false;
            {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = recordLocked()) reserved = record->p944_inventory.beginRegistrySend();
            }
            if (!reserved || !send(packet, std::move(prepared.body), std::move(shared)) ||
                !publishRegistry(prepared.binding)) reject();
            return;
        }
        if (id == Id::InventoryContent || id == Id::InventorySlot || id == Id::InventoryTransaction) {
            auto binding = selected.p944_item_binding;
            auto status = ConvertInventory(id, body, target, binding.get(), protocol, selected.protocol);
            if (!binding) {
                auto saved = std::make_unique<P1001BodyPacket>(packet, std::move(stream.mBuffer));
                auto route = P2168InventoryDelivery::kRejected;
                {
                    std::scoped_lock lock(mIngressMutex);
                    if (auto* record = recordLocked()) route = record->p944_inventory.route(status, saved, binding);
                }
                if (route == P2168InventoryDelivery::kDeferred) return;
                if (route == P2168InventoryDelivery::kRejected) { reject(); return; }
                if (binding) status = ConvertInventory(id, saved->body(), target, binding.get(), protocol, selected.protocol);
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
                        status = ConvertP2225CraftingCatalog(pending->body(), *binding, target,
                            SelectLegacyBlockProjector(selected.protocol), nullptr, next.get());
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
        } else if (p121 && selected.protocol <= 827 && wireId == 72) {
            if (ConvertP2225GameRulesToEarlyP121(body, target)) (void)send(packet, std::move(target));
            else omit();
        } else if (earlyP121 && (wireId == 161 || wireId == 307 || (wireId == 308 && selected.protocol <= 776))) {
            const bool converted = wireId == 161 ? ConvertP2225MoveCorrectionToEarlyP121(body, target, selected.protocol) :
                wireId == 307 ? ConvertP2225InventoryOptionsToEarlyP121(body, target) :
                                ConvertP2225SetHudToP776(body, target);
            if (converted) (void)send(packet, std::move(target));
            else omit();
        } else if (before898 && (wireId == 28 || wireId == 79)) {
            const bool converted = wireId == 28 ? ConvertP2225MobEffectToP121(selected.protocol, body, target) :
                ConvertP2225CommandOutputToP121(body, target);
            if (converted) (void)send(packet, std::move(target));
            else omit();
        } else if (p121 && selected.protocol <= 712 && wireId == 29) {
            if (ConvertP2225UpdateAttributesToP121(body, target) == P2225ActorDataConversionStatus::Converted)
                (void)send(packet, std::move(target));
            else omit();
        } else if (p121 && selected.protocol <= 686 && (wireId == 41 || wireId == 61)) {
            const bool converted = wireId == 41 ? ValidateP975NativeGameplayBody(wireId, body) &&
                ConvertP2225SetActorLinkToP121(body, target) == P2225ActorDataConversionStatus::Converted :
                ConvertP2225ChangeDimensionToP686(body, target);
            if (converted) (void)send(packet, std::move(target));
            else omit();
        } else if (wireId != 119 && wireId != 27 && wireId != 300 &&
            (ValidateP975NativeBootstrapBody(wireId, body, identifiers) || ValidateP975NativeGameplayBody(wireId, body))) {
            if (current()) origin(source, packet, subId);
        } else {
            const bool reuse = cache.cache && (native::CacheLegacyNotification(id, !!selected.p944_item_binding) ||
                                               (p121 && id == Id::AvailableActorIDList));
            if (auto shared = reuse ? cache.find() : nullptr) {
                (void)send(packet, {}, std::move(shared));
            } else if (is924 ? ConvertNotification<Legacy924Or944::P924>(id, body, target, selected.p944_item_binding, selected.protocol)
                             : ConvertNotification<Legacy924Or944::P944>(id, body, target, selected.p944_item_binding, selected.protocol)) {
                auto converted = reuse ? cache.remember(target) : nullptr;
                (void)send(packet, std::move(target), std::move(converted));
            } else if (EssentialP944Notification(id)) reject();
            else omit();
        }
    } catch (...) { reject(); }
}

} // namespace magicstar
#endif
