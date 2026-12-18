#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/BlockRegistrySnapshot.h"
#include "MagicStar/Native/ItemRegistryAccess.h"
#include "MagicStar/Native/LegacyPacketObservation.h"
#include "MagicStar/Native/LegacyTranslation.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/Native/P2225CompatibilityChecks.h"
#include "MagicStar/PacketAdapters/Common/LegacyOffhandFeedback.h"
#include "MagicStar/PacketAdapters/P944/P944Inventory.h"
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/Native/WindowsRoster.h"
#include "MagicStar/PacketAdapters/Common/LegacyPlayerNotices.h"
#include "MagicStar/PacketAdapters/P1001/P1001BodyPacket.h"
#include "MagicStar/PacketAdapters/P121/P121Actor.h"
#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"
#include "MagicStar/PacketAdapters/P121/P121Camera.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/PacketAdapters/P121/P898EnchantOptions.h"
#include "MagicStar/PacketAdapters/P2168/P2168OptionalBootstrap.h"
#include "MagicStar/PacketAdapters/P924/P924Gameplay.h"
#include "MagicStar/PacketAdapters/P944/P944Actor.h"
#include "MagicStar/PacketAdapters/P944/P944AvailableCommands.h"
#include "MagicStar/PacketAdapters/P2193/P2193GearContent.h"
#include "MagicStar/PacketAdapters/P944/P944Biome.h"
#include "MagicStar/PacketAdapters/P975/P975BlockActor.h"
#include "MagicStar/PacketAdapters/P975/P975Camera.h"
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
#include "MagicStar/PacketAdapters/P2225/P2225LocatorBar.h"
#include "MagicStar/PacketAdapters/P2225/P2225InventorySlotReader.h"
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
#include "MagicStar/Runtime/MixedNativeLane.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/NetworkSystem.h"
#include <mutex>
#endif
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/Bedrock.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/deps/core/utility/ReadOnlyBinaryStream.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/network/MinecraftPackets.h"
#include "mc/network/packet/AddPlayerPacket.h"
#include "mc/network/packet/ItemData.h"
#include "mc/network/packet/ItemRegistryPacket.h"
#include "mc/network/packet/PlayerListPacket.h"
#include "mc/network/packet/StartGamePacket.h"
#include "mc/world/actor/player/Player.h"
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

#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
[[nodiscard]] bool HasLiveWitnessedP944Peer(
    NetworkSystem& network, NetworkIdentifier const& source, LatestConnectionSelection const& selected,
    bool primary) noexcept {
    const auto lane = source.mType == NetworkIdentifier::Type::RakNet ? MixedNativeLane::RakNet : MixedNativeLane::Other;
    if (!selected.peer || selected.sequence == 0 ||
        !AllowsMixedNativeLane(true, selected.protocol, lane, primary)) return false;

    try {
        std::shared_ptr<BatchedNetworkPeer> nativePeer;
        {
            std::scoped_lock lock(*network.mConnectionsMutex);
            if (const auto* connection = network.getConnectionFromId(source))
                nativePeer = connection->mBatchedPeer.lock();
        }
        return SameIngressPeer(nativePeer, selected.peer);
    } catch (...) {
        return false;
    }
}

template <typename Current>
[[nodiscard]] bool CanInvokeWitnessedP944Send(
    NetworkSystem& network, NetworkIdentifier const& source, LatestConnectionSelection const& selected,
    bool primary, Current const& current) noexcept {
    try {
        // Check the captured ledger generation after releasing the native lock.
        // This is the last check before origin; origin still resolves the ID again.
        return HasLiveWitnessedP944Peer(network, source, selected, primary) && current();
    } catch (...) {
        return false;
    }
}
#endif

PlayerListConversionStatus ConvertP121UwpRoster(Packet const& packet,
                                              LegacyPlayerListColour colour,
                                              std::vector<std::string>& groups) {
    native::WindowsRoster roster;
    if (!roster.prepare(packet)) return PlayerListConversionStatus::Malformed;
    BinaryStream body;
    (roster.projected ? *roster.projected : packet).write(body);
    return ConvertP2225PlayerListToP975(body.mBuffer, groups, colour, roster.uwp);
}

constexpr LegacyPlayerListColour P121RosterColour(int protocol) {
    return protocol < 800 ? LegacyPlayerListColour::Absent : LegacyPlayerListColour::Present;
}

bool ValidateP121UwpActor() try {
    auto sample = MinecraftPackets::createPacket(Id::AddPlayer);
    if (!sample || !native::IsNativeWindowsPacket<Id::AddPlayer>(*sample)) return false;
    auto& actor = static_cast<AddPlayerPacket&>(*sample);
    actor.mName.get() = "Fixture";
    actor.mRuntimeId.get().rawID = 77;
    for (auto device : {"device", ""}) {
        actor.mDeviceId.get() = device;
        actor.mBuildPlatform = BuildPlatform::Win32;
        std::shared_ptr<Packet> projected;
        if (!native::PrepareWindowsPlayer(actor, 685, projected) || projected) return false;
        BinaryStream expected;
        actor.write(expected);
        auto& bytes = expected.mBuffer;
        if (!std::string_view(bytes).ends_with(std::string_view{"\x08\0\0\0", 4})) return false;
        actor.mBuildPlatform = BuildPlatform::UwpDeprecated;
        const auto verify = [&](int protocol, char platform) {
            if (!native::PrepareWindowsPlayer(actor, protocol, projected) || !projected ||
                projected->getId() != Id::AddPlayer || actor.mBuildPlatform != BuildPlatform::UwpDeprecated) return false;
            BinaryStream actual;
            projected->write(actual);
            bytes[bytes.size() - 4] = platform;
            if (actual.mBuffer != bytes) return false;
            std::shared_ptr<Packet> nested;
            if (!native::PrepareWindowsPlayer(*projected, protocol, nested) || nested) return false;
            if (platform == 7) {
                std::string converted;
                if (ConvertP2225ActorToP944<Legacy924Or944::P924>(12, bytes, converted, nullptr, protocol) !=
                    P2225ActorDataConversionStatus::Converted ||
                    !std::string_view(converted).ends_with(std::string_view(bytes).substr(bytes.size() - 4)))
                    return false;
            }
            return true;
        };
        for (int protocol : {924, 944, 975, 1001, 2168, 2193, 2225, 2259}) {
            if (!verify(protocol, 8)) return false;
        }
        for (int protocol : kP121SupportedProtocols) {
            if (!verify(protocol, 7)) return false;
        }
    }
    return true;
} catch (...) { return false; }

bool ValidateP121UwpRoster(LegacyPlayerListColour colour) {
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
        BinaryStream win32;
        packet.write(win32);
        native::WindowsRoster modern;
        if (!modern.prepare(packet) || modern.projected || !modern.uwp.empty()) return false;
        std::vector<std::string> expected, actual;
        if (ConvertP121UwpRoster(packet, colour, expected) != PlayerListConversionStatus::Converted || expected.size() != 3)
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
        if (!modern.prepare(packet) || !modern.projected) return false;
        BinaryStream projected;
        modern.projected->write(projected);
        if (projected.mBuffer != win32.mBuffer || modern.projected->mSenderSubId != packet.mSenderSubId ||
            modern.projected->mReliability != packet.mReliability || modern.projected->mPriority != packet.mPriority ||
            modern.projected->mCompressible != packet.mCompressible || modern.projected->mHandler != packet.mHandler ||
            modern.projected->getSerializationMode() != packet.getSerializationMode()) return false;
        P1001BodyPacket wrapped(packet, std::string(win32.mBuffer));
        if (!modern.prepare(wrapped) || modern.projected || !modern.uwp.empty()) return false;
        return ConvertP121UwpRoster(packet, colour, actual) == PlayerListConversionStatus::Converted && actual == expected &&
               std::get<Add>(entries[0]).mBuildPlatform == BuildPlatform::UwpDeprecated &&
               std::get<Add>(entries[1]).mBuildPlatform == BuildPlatform::Win32 &&
               std::get<Add>(entries[3]).mBuildPlatform == BuildPlatform::UwpDeprecated;
    } catch (...) { return false; }
}

P944InventoryStatus ConvertInventory(Id id, std::string_view body, std::string& target,
                                     const P944ItemBinding* binding, Legacy924Or944 layout, int protocol,
                                     P944InventoryWindow* opened = nullptr) {
    switch (id) {
    case Id::InventoryContent:
        return ConvertP2225InventoryContentToP944(body, target, binding, layout, protocol, opened);
    case Id::InventorySlot:
        return ConvertP2225InventorySlotToP944(body, target, binding, layout, protocol,
                                              opened ? *opened : P944InventoryWindow{});
    case Id::InventoryTransaction:
        return ConvertP2225InventoryTransactionToP944(body, target, binding, layout, protocol);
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
                         P944InventoryState::BindingPtr const& binding, int protocol, std::uint64_t recipient) {
    using Pack = ResourcePackConversionStatus;
    using Inventory = P944InventoryStatus;
    using Actor = P2225ActorDataConversionStatus;
    using Terrain = P2225ChunkConversionStatus;
    using Movement = PlayerMovementConversionStatus;
    constexpr bool is924 = Protocol == Legacy924Or944::P924;
    const auto project = SelectLegacyBlockProjector(protocol);
    const bool p121 = P121ReadinessBit(protocol) != 0;
    switch (id) {
    case Id::LocatorBarPacket:
        return protocol == 944 && ConvertP2225LocatorBarToP944(body, target);
    case Id::CameraSpline:
        return !p121 && ConvertP2225CameraSplineToP975(body, target) == CameraPresetsStatus::Converted;
    case Id::ResourcePacksInfo:
        return (p121 ? ConvertP2225ResourcePacksInfoToP121(protocol, body, target)
                     : ConvertP2225ResourcePacksInfoToP975(body, target)) == Pack::Converted;
    case Id::ResourcePackStack:
        return (p121 ? ConvertP2225ResourcePackStackToP121(protocol, body, target)
                     : ConvertP2225ResourcePackStackToP975(body, target)) == Pack::Converted;
    case Id::ResourcePackDataInfo: return ConvertP2225ResourcePackDataInfoToP975(body, target) == Pack::Converted;
    case Id::ResourcePackChunkData: return ConvertP2225ResourcePackChunkDataToP975(body, target) == Pack::Converted;
    case Id::PlayerEquipment: case Id::MobArmorEquipment:
        return binding && ConvertP2225EquipmentToP944(static_cast<std::uint32_t>(id), body, target,
            binding.get(), protocol, recipient) == Inventory::Converted;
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
        return ConvertP2225LevelEventForLegacy(body, target, project, [&](auto item) {
            return binding ? binding->TargetId(item) : std::nullopt;
        }) == P975LevelEventStatus::Converted;
    case Id::TileEvent: return ConvertP2225BlockEventToP975(body, target) == P975LevelEventStatus::Converted;
    case Id::LevelEventGeneric: return ConvertP2225LevelEventGenericToP975(body, target) == P975LevelEventStatus::Converted;
    case Id::BlockActorData: return ConvertP2225BlockActorDataToP975(body, target) == P975BlockActorStatus::kConverted;
    case Id::AddPlayer: case Id::AddActor: case Id::AddItemActor: case Id::SetActorData:
        return ConvertP2225ActorToP944<Protocol>(static_cast<std::uint32_t>(id), body, target, binding.get(), protocol) ==
            Actor::Converted;
    case Id::ActorEvent: return ProjectP2225ActorEventToP944(body, target, binding.get(), protocol);
    case Id::AvailableActorIDList: {
        detail::StartGameCursor cursor(body);
        if (!detail::ReadNetworkNbtCompound(cursor) || !cursor.finished()) return false;
        if (p121) return BuildP121ActorDirectory(protocol, target);
        target.assign(detail::kP944ActorDirectory, sizeof(detail::kP944ActorDirectory) - 1);
        return true;
    }
    case Id::Animate:
        return p121 && protocol < 898 ? ConvertP2225AnimateToP121(protocol, body, target) :
            ProjectP2225LegacyAnimate(body, target) == AnimateConversionStatus::Converted;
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
    case Id::MoveAbsoluteActor:
        return ConvertP2225GameplayToP975(static_cast<std::uint32_t>(id), body, target) == P975GameplayStatus::Converted;
    case Id::MoveDeltaActor: return convertP2225MoveActorDeltaToP1001(body, target) == Movement::Converted;
    case Id::DimensionDataPacket: return ConvertP2225DimensionDataToP944(body, target) == P944DimensionStatus::Converted;
    default: return ProjectLegacyPlayerNotice(protocol, static_cast<std::uint32_t>(id), body, target, recipient);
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
    if (ready && !ValidateP121UwpActor()) {
        mod.getLogger().warn("MagicStar p121_uwp stage=actor_projection_rejected");
        return 0;
    }
    if (ready) mod.getLogger().info("MagicStar p121_uwp stage=actor_projection_verified");
    for (auto colour : {LegacyPlayerListColour::Absent, LegacyPlayerListColour::Present}) {
        unsigned affected = 0;
        for (int protocol : kP121SupportedProtocols)
            if (P121RosterColour(protocol) == colour) affected |= P121ReadinessBit(protocol);
        if (!(ready & affected)) continue;
        if (!ValidateP121UwpRoster(colour)) {
            ready &= ~affected;
            mod.getLogger().warn("MagicStar p121_uwp stage=roster_projection_rejected mask={}", affected);
        } else {
            mod.getLogger().info("MagicStar p121_uwp stage=roster_projection_verified mask={}", affected);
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
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
    const bool witnessedExternal = UsesWitnessedMixedExternalRegistry(selected.protocol);
    const bool witnessedItemRegistry = witnessedExternal && id == Id::ItemRegistryPacket;
    const bool witnessedRecipes = witnessedExternal && (id == Id::CraftingData || id == Id::UnlockedRecipes);
    const bool witnessedInventory = witnessedExternal &&
        (id == Id::InventoryContent || id == Id::InventorySlot || id == Id::InventoryTransaction);
#endif
    const auto current = [&] { return IsCurrentLegacyWorldSelection(source, selected); };
    const auto recordLocked = [&] { return FindLegacyWorldRecord(selected.connection_identity, selected); };
    const auto reject = [&] {
#if MAGICSTAR_MANAGED_RAKNET_LAB
        static native::LegacyPacketObservation rejected;
        if (wireId < 1024) rejected.note(getSelf(), selected.protocol, wireId, "egress_rejected");
#endif
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
        // Owned sends handle failures by their exact ticket, not an address-based disconnect.
        if (witnessedItemRegistry || witnessedRecipes) return;
        // A failed conversion or a throwing origin can race native replacement.
        // The existing rejection checks the exact generation, including Closing.
        if (!HasLiveWitnessedP944Peer(origin.network, source, selected,
                subId == SubClientId::PrimaryClient && packet.mSenderSubId == SubClientId::PrimaryClient)) return;
        if (witnessedInventory) {
            // Once the exact directory lane has failed, later dependent
            // inventory must not indirectly schedule a native disconnect.
            // Check and schedule in one ledger lock to exclude a concurrent
            // Pending -> Abandoned transition between the two decisions.
            try {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = recordLocked(); record && !record->p944_inventory.registryAbandoned())
                    MarkLatestClosing(*record, selected);
            } catch (...) {}
            return;
        }
#endif
        rejectLatestStartGame(source, subId, selected);
    };
    if (subId != SubClientId::PrimaryClient || packet.mSenderSubId != SubClientId::PrimaryClient ||
        selected.disposition != LatestStartGameDisposition::Convert || !current()) return;
    if (selected.p944_item_binding && selected.p944_item_binding->protocol() != selected.protocol) { reject(); return; }
    if (OmitP975ServerPacket(wireId) || (is924 && IsP944OnlyPacket(wireId)) ||
        (p121 && id == Id::VoxelShapesPacket) ||
        IsUnavailableEarlyP121Packet(selected.protocol, wireId)) { omit(); return; }

    try {
        native::LegacyPacketBodyStream packetStream(id, mTranslationCache.get());
        auto& stream = packetStream.stream();
        std::shared_ptr<const P944InventoryWindow> window;
        P944InventoryWindow projectedWindow;
        const auto invoke = [&](Packet const& outgoing) {
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
            if (!CanInvokeWitnessedP944Send(origin.network, source, selected,
                    subId == SubClientId::PrimaryClient && outgoing.mSenderSubId == SubClientId::PrimaryClient,
                    current)) return false;
#endif
            if (window || id == Id::ContainerOpen || id == Id::ContainerClose ||
                id == Id::UpdateTrade || id == Id::ChangeDimension) {
                std::scoped_lock lock(mIngressMutex);
                auto* record = recordLocked();
                if (!record) return false;
                auto& active = record->p944_window;
                // Publish before a reentrant slot delta. Retaining the handle
                // distinguishes two consecutive uses of the same numeric window.
                if (id == Id::UpdateEquip) {
                    if (record->p944_inventory.binding() != selected.p944_item_binding) return false;
                    active = window;
                } else if (id == Id::ContainerOpen) {
                    const auto opened = P944InventoryWindow::Open(stream.mBuffer);
                    active = opened.id() && selected.protocol > 712 && selected.p944_item_binding &&
                             record->p944_inventory.binding() == selected.p944_item_binding
                        ? std::make_shared<const P944InventoryWindow>(opened) : nullptr;
                } else if (id == Id::InventorySlot || id == Id::InventoryContent) {
                    if (active != window || record->p944_inventory.binding() != selected.p944_item_binding) return false;
                    if (id == Id::InventoryContent && window->isStorage())
                        active = std::make_shared<const P944InventoryWindow>(projectedWindow);
                } else if (id != Id::ContainerClose || (active && !stream.mBuffer.empty() &&
                           active->id() == static_cast<std::uint8_t>(stream.mBuffer.front()))) {
                    active.reset();
                }
            }
            origin(source, outgoing, subId);
            return true;
        };
        const auto send = [&](Packet const& original, std::string target, TranslationCacheAccess::Body shared = {}) {
            if (!current()) return false;
            if (shared) {
                const P1001BodyPacket converted(std::move(shared), original);
                return invoke(converted);
            } else {
                const P1001BodyPacket converted(original, std::move(target));
                return invoke(converted);
            }
        };
        const auto publishRegistry = [&](P944InventoryState::BindingPtr const& binding) {
            for (;;) {
                if (!origin.matchesRecipient(*this, source, packet, subId, selected)) return false;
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
        if (id == Id::CameraPresets || id == Id::CameraInstruction) {
            std::uint64_t revision;
            std::uint32_t count;
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = recordLocked();
                if (!record) return;
                if (id == Id::CameraPresets) {
                    // A failed replacement must not leave the prior indices selectable.
                    ++record->cameraPresetRevision;
                    record->cameraPresetCount = 0;
                }
                revision = record->cameraPresetRevision;
                count = record->cameraPresetCount;
            }
            packet.write(stream);
            std::string target;
            if (id == Id::CameraPresets) {
                if (ConvertP2225CameraPresetsToLegacy(selected.protocol, stream.mBuffer, target) !=
                    CameraPresetsStatus::Converted) { omit(); return; }
                packet_adapters::detail::PacketCursor directory(target);
                count = directory.var32();
            } else if (!ConvertLegacyCameraInstruction(selected.protocol, stream.mBuffer, count, target)) {
                omit();
                return;
            }
            {
                std::scoped_lock lock(mIngressMutex);
                const auto* record = recordLocked();
                if (!record || record->cameraPresetRevision != revision) return;
            }
            if (!send(packet, std::move(target)) || id != Id::CameraPresets) return;
            std::scoped_lock lock(mIngressMutex);
            if (auto* record = recordLocked(); record && record->cameraPresetRevision == revision)
                record->cameraPresetCount = count;
            return;
        }
        if (id == Id::PlayerList) {
            std::vector<std::string> groups;
            const auto convert = [&] {
                if (SupportsP121Uwp(selected.protocol)) {
                    return ConvertP121UwpRoster(packet, P121RosterColour(selected.protocol), groups);
                }
                packet.write(stream);
                return ConvertP2225PlayerListToP975(stream.mBuffer, groups);
            };
            if (convert() != PlayerListConversionStatus::Converted) { reject(); return; }
            for (auto& group : groups) if (!send(packet, std::move(group))) return;
            return;
        }
        packet.write(stream);
        const auto body = std::string_view(stream.mBuffer);
        const TranslationCacheAccess cache{mTranslationCache.get(), selected.protocol, wireId, body};
        std::string target;
        if (selected.protocol == 924 && id == Id::VoxelShapesPacket) {
            if (ConvertP2225VoxelShapesToP924(body, target)) (void)send(packet, std::move(target));
            else omit();
            return;
        }
        if (id == Id::UpdateEquip || id == Id::UpdateTrade) {
            const auto& binding = selected.p944_item_binding;
            if (!binding) { omit(); return; }
            if (id == Id::UpdateEquip) {
                const auto mount = P944MountWindow::Read(body);
                if (!SupportsLegacyMountItems(mount.layout(), *binding)) { omit(); return; }
                window = std::make_shared<const P944InventoryWindow>(mount);
            } else if (!ValidateLegacyUpdateTrade(body, *binding, SelectLegacyBlockProjector(selected.protocol))) {
                omit();
                return;
            }
            if (current()) (void)invoke(packet);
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
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
            static_assert(!P121EmbedsItemRegistry(819) && !P121EmbedsItemRegistry(898) &&
                          !P121EmbedsItemRegistry(924));
            const bool witnessedStartGame = witnessedExternal && !embedsItemRegistry;
            const auto stillLive = [&] {
                // SendP944Packet has already checked both subclient IDs.
                return CanInvokeWitnessedP944Send(origin.network, source, selected, true, current);
            };
            if (!stillLive()) return;
#endif
            switch (ReserveP2168StartGame(source, selected, identity)) {
            case P2168StartGameSend::Reserved: {
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
                if (witnessedStartGame) {
                    try {
                        const bool invoked = send(packet, std::move(target));
                        if (invoked && stillLive()) {
                            CompleteP2168StartGame(source, selected, identity);
                            return;
                        }
                    } catch (...) {
                        // A throwing origin may have run native callbacks. Do not retry or publish.
                    }
                    // Release only this reservation. Do not schedule an address-based disconnect.
                    try {
                        std::scoped_lock lock(mIngressMutex);
                        if (auto* exact = mIngressConnections.findExact(selected);
                            exact && exact->pending_start_game && exact->pending_start_game->player == identity) {
                            exact->pending_start_game.reset();
                        }
                    } catch (...) {}
                    return;
                }
#endif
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
                if (origin.matchesRecipient(*this, source, packet, subId, selected))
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
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
                if (witnessedItemRegistry) {
                    bool digestUnavailable = false;
                    const auto digest = [&](std::string_view bytes) {
                        auto value = native::Sha256Lowercase(bytes);
                        digestUnavailable |= !value;
                        return value;
                    };
                    if (PrepareP944ItemRegistryWithDigest(body, digest, prepared, protocol, selected.protocol) !=
                        P944RegistryStatus::Converted) {
                        // Definite codec failure only. A transient SHA error
                        // (even while restoring the alternate order), throw,
                        // stale connection, or existing valid ticket is not
                        // evidence that this first directory is invalid.
                        if (!digestUnavailable && HasLiveWitnessedP944Peer(origin.network, source, selected, true)) {
                            bool abandoned = false;
                            {
                                std::scoped_lock lock(mIngressMutex);
                                if (auto* record = recordLocked())
                                    abandoned = record->p944_inventory.failPendingRegistry();
                            }
                            if (abandoned) {
                                static native::LegacyPacketObservation registryObservation;
                                registryObservation.note(getSelf(), selected.protocol, wireId, "initial_registry_invalid");
                            }
                        }
                        return;
                    }
                } else
#endif
                if (PrepareP944ItemRegistry(body, native::Sha256Lowercase, prepared, protocol, selected.protocol) !=
                    P944RegistryStatus::Converted) {
                    reject(); return;
                }
                shared = cache.remember(prepared.body, prepared.binding, sizeof(P944ItemBinding));
            }
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
            if (witnessedItemRegistry) {
                if (!prepared.binding || prepared.binding->protocol() != selected.protocol ||
                    (shared ? shared->empty() : prepared.body.empty())) return;
                const P1001BodyPacket registry = shared ? P1001BodyPacket(std::move(shared), packet) :
                                                           P1001BodyPacket(packet, std::move(prepared.body));
                const auto withLiveRegistryRecord = [&](auto&& checkOrAdvance) {
                    // Copy the native peer under its lock, then verify the exact ledger.
                    // Neither lock may be held across origin or packet conversion.
                    if (!HasLiveWitnessedP944Peer(origin.network, source, selected, true)) return false;
                    std::scoped_lock lock(mIngressMutex);
                    if (auto* record = recordLocked()) return checkOrAdvance(record->p944_inventory);
                    return false;
                };
                std::optional<P944InventoryState::RegistrySendTicket> ticket;
                if (!withLiveRegistryRecord([&](auto& inventory) {
                        ticket = inventory.beginOwnedRegistrySend();
                        return ticket.has_value();
                    })) {
                    // No new owner: a validated reentrant registry must not start another send.
                    // A spent or already published registry is not a retry either.
                    return;
                }

                bool nativeCallStarted = false;
                try {
                    // This is the last fallible gate: witness the native peer, then
                    // mark the exact ticket. After marking, invoke the materialized
                    // packet immediately; native send still resolves its ID again.
                    nativeCallStarted = withLiveRegistryRecord([&](auto& inventory) {
                        return inventory.markOwnedRegistryNativeCallStarted(*ticket);
                    });
                    if (nativeCallStarted) {
                        origin(source, registry, subId);
                        // Native returned; this is not an acknowledgement from the client.
                        const bool nativeCallReturned = withLiveRegistryRecord([&](auto& inventory) {
                            return inventory.markOwnedRegistryNativeCallReturned(*ticket);
                        });
                        const auto draining = [&](const auto& inventory) {
                            return inventory.isOwnedRegistryDraining(*ticket);
                        };
                        const auto sendPending = [&](const auto& pending) {
                            if (!pending || pending->mSenderSubId != SubClientId::PrimaryClient) return false;
                            std::string projected;
                            if (ConvertInventory(pending->getId(), pending->body(), projected,
                                    prepared.binding.get(), protocol, selected.protocol) != P944InventoryStatus::Converted)
                                return false;
                            const P1001BodyPacket outgoing(*pending, std::move(projected));
                            if (!withLiveRegistryRecord(draining)) return false;
                            origin(source, outgoing, subId);
                            return withLiveRegistryRecord(draining);
                        };
                        if (nativeCallReturned) {
                            for (;;) {
                                P944InventoryState::RegistrySendStep step = P944InventoryState::Rejected{};
                                if (!withLiveRegistryRecord([&](auto& inventory) {
                                        step = inventory.advanceOwnedRegistrySend(*ticket, prepared.binding);
                                        return !std::holds_alternative<P944InventoryState::Rejected>(step);
                                    })) break;
                                if (std::holds_alternative<P944InventoryState::Published>(step)) return;
                                const auto* batch = std::get_if<P944InventoryState::Batch>(&step);
                                if (!batch) break;
                                bool completedBatch = true;
                                for (const auto& pending : *batch) {
                                    if (sendPending(pending)) continue;
                                    completedBatch = false;
                                    break;
                                }
                                if (!completedBatch) break;
                            }
                        }
                    }
                } catch (...) {
                    // A throwing origin may already have run native callbacks. Never replay it.
                }
                // Cleanup of the original ticket can still be safe even after native peer replacement.
                // A failed witness is never a reason to touch the replacement's inventory or disconnect it.
                try {
                    std::scoped_lock lock(mIngressMutex);
                    if (auto* exact = mIngressConnections.findExact(selected)) {
                        if (nativeCallStarted) (void)exact->p944_inventory.abandonOwnedRegistrySend(*ticket);
                        else (void)exact->p944_inventory.abortOwnedRegistrySend(*ticket);
                    }
                } catch (...) {}
                return;
            }
#endif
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
            if (id == Id::InventoryTransaction && OmitLegacyOffhandShieldFeedback(
                    selected.protocol, selected.recipientRuntimeId, body, native::ResolveNumericItem)) {
                observation.note(getSelf(), selected.protocol, wireId, "offhand_shield_feedback_omitted");
                return;
            }
            auto binding = selected.p944_item_binding;
            // Reusable window IDs 1..100 fit one byte in both the snapshot's
            // VarInt and the delta's byte. Fixed player slots need no lookup.
            const auto first = body.empty() ? 0 : static_cast<std::uint8_t>(body.front());
            if (binding && id != Id::InventoryTransaction && first > 0 && first <= 100) {
                std::scoped_lock lock(mIngressMutex);
                const auto* record = recordLocked();
                if (!record || record->p944_inventory.binding() != binding) return;
                if (record->p944_window && record->p944_window->id() == first) {
                    window = record->p944_window;
                    projectedWindow = *window;
                }
            }
            auto status = ConvertInventory(id, body, target, binding.get(), protocol, selected.protocol,
                                           window ? &projectedWindow : nullptr);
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
            if (status != P944InventoryStatus::Converted) {
#if MAGICSTAR_MANAGED_RAKNET_LAB
                static native::LegacyPacketObservation inventoryFailure;
                const auto reason = [&] {
                    if (status == P944InventoryStatus::Malformed) return "inventory_malformed";
                    if (status == P944InventoryStatus::TooLarge) return "inventory_over_budget";
                    P2225InventorySlotView slot;
                    if (!selected.p944_item_binding || id != Id::InventorySlot ||
                        !ReadP2225InventorySlot(body, slot)) return "inventory_unsupported";
                    if (slot.container) return "slot_named_unsupported";
                    if (slot.items().size() > 1) return "slot_storage_unsupported";
                    if (slot.window_id == 0) return "slot_inventory_unnamed";
                    return slot.window_id <= 100 ? "slot_regular_unnamed" : "slot_special_unnamed";
                };
                inventoryFailure.note(getSelf(), selected.protocol, wireId, reason());
#endif
                reject();
                return;
            }
#if MAGICSTAR_MANAGED_RAKNET_LAB
            if (id == Id::InventorySlot && selected.p944_item_binding && InventoryObservationEnabled()) {
                P2225InventorySlotView slot;
                if (ReadP2225InventorySlot(body, slot) && !slot.container) {
                    const auto items = slot.items();
                    if (slot.window_id == 119 && items.size() == 1) {
                        static native::LegacyPacketObservation offhand;
                        offhand.note(getSelf(), selected.protocol, wireId, "offhand_unnamed_converted");
                    } else if (items.size() == 2 && packet_adapters::detail::IsP944EmptyItem(items.front())) {
                        if (slot.window_id == 119) {
                            static native::LegacyPacketObservation offhandStorage;
                            offhandStorage.note(getSelf(), selected.protocol, wireId, "offhand_empty_storage_converted");
                        } else if (slot.window_id == 0) {
                            static native::LegacyPacketObservation playerStorage;
                            playerStorage.note(getSelf(), selected.protocol, wireId, "inventory_empty_storage_converted");
                        }
                    }
                }
            }
#endif
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
            if (witnessedExternal) {
                // A missed native witness is not a malformed item or a reason
                // to close a reentrant successor. The last-hop check is silent.
                (void)send(packet, std::move(target));
                return;
            }
#endif
            if (!send(packet, std::move(target))) reject();
            return;
        }
        if (id == Id::CraftingData || id == Id::UnlockedRecipes) {
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
            if (witnessedRecipes) {
                const auto& binding = selected.p944_item_binding;
                if (!binding || binding->protocol() != selected.protocol) return;
                const auto traffic = id == Id::CraftingData ? RecipeTraffic::Directory : RecipeTraffic::Unlocks;
                const auto withRecipeRecord = [&](auto&& checkOrAdvance) {
                    std::scoped_lock lock(mIngressMutex);
                    if (auto* record = recordLocked(); record && record->p944_inventory.binding() == binding)
                        return checkOrAdvance(record->p944_recipes);
                    return false;
                };
                const auto withLiveRecipeRecord = [&](auto&& checkOrAdvance) {
                    return HasLiveWitnessedP944Peer(origin.network, source, selected, true) &&
                        withRecipeRecord(checkOrAdvance);
                };
                P975RecipeState::OwnedPacket frame = std::make_shared<const P1001BodyPacket>(packet, std::move(stream.mBuffer));
                std::optional<P975RecipeState::OwnedRecipeSend> leased;
                if (!withRecipeRecord([&](auto& delivery) {
                        return delivery.routeOwned(selected.sequence, traffic, std::move(frame), leased) == RecipeRoute::Ready;
                    })) return;

                while (leased) {
                    const auto ticket = leased->ticket;
                    const auto cleanup = [&](bool abandon) noexcept {
                        try {
                            std::scoped_lock lock(mIngressMutex);
                            if (auto* exact = mIngressConnections.findExact(selected)) {
                                if (abandon) (void)exact->p944_recipes.abandonOwned(ticket);
                                else (void)exact->p944_recipes.cancelOwnedBeforeCall(ticket);
                            }
                        } catch (...) {}
                    };
                    bool nativeCallStarted = false;
                    bool knownBad = false;
                    try {
                        const auto& pending = leased->packet;
                        const auto& catalog = leased->catalog;
                        const bool directory = leased->traffic == RecipeTraffic::Directory;
                        P975RecipeState::Catalog published;
                        TranslationCacheAccess::Body shared;
                        std::string projected;
                        auto status = P944InventoryStatus::Malformed;
                        if (pending && pending->mSenderSubId == SubClientId::PrimaryClient) {
                            if (directory && pending->getId() == Id::CraftingData) {
                                const TranslationCacheAccess recipes{catalog ? nullptr : mTranslationCache.get(),
                                    selected.protocol, static_cast<std::uint32_t>(Id::CraftingData), pending->body()};
                                shared = recipes.find(&published);
                                if (shared) {
                                    if (published) status = P944InventoryStatus::Converted;
                                } else {
                                    auto next = catalog ? std::make_shared<P975RecipeCatalog>(*catalog) :
                                                          std::make_shared<P975RecipeCatalog>();
                                    status = ConvertP2225CraftingCatalog(pending->body(), *binding, projected,
                                        SelectLegacyBlockProjector(selected.protocol), nullptr, next.get());
                                    published = std::move(next);
                                    if (status == P944InventoryStatus::Converted && recipes.cache)
                                        shared = recipes.remember(projected, published, published->retainedBytes());
                                }
                            } else if (!directory && pending->getId() == Id::UnlockedRecipes && catalog) {
                                status = ConvertP2225RecipeUnlocksToP975(pending->body(), *catalog, projected);
                            }
                        }

                        std::optional<P975RecipeState::OwnedRecipeSend> next;
                        if (status != P944InventoryStatus::Converted) {
                            knownBad = true;
                            if (directory) { cleanup(true); return; }
                            bool skipped = false;
                            {
                                // This only discards a known bad old unlock. Any next valid packet
                                // still needs its own live peer and exact ticket before native send.
                                std::scoped_lock lock(mIngressMutex);
                                if (auto* exact = mIngressConnections.findExact(selected);
                                    exact && exact->p944_inventory.binding() == binding)
                                    skipped = exact->p944_recipes.skipOwnedUnlockBeforeCall(ticket, next);
                            }
                            if (skipped) {
                                leased = std::move(next);
                                continue;
                            }
                        } else {
                            const P1001BodyPacket outgoing = shared ? P1001BodyPacket(std::move(shared), *pending) :
                                                                      P1001BodyPacket(*pending, std::move(projected));
                            // Last fallible gate; once marked, invoke the materialized packet immediately.
                            nativeCallStarted = withLiveRecipeRecord([&](auto& delivery) {
                                return delivery.markOwnedCallStarted(ticket);
                            });
                            if (nativeCallStarted) {
                                origin(source, outgoing, subId);
                                // Normal return is not a client acknowledgement. Commit only the same ticket.
                                if (withLiveRecipeRecord([&](auto& delivery) {
                                        return delivery.markOwnedCallReturned(ticket) &&
                                            delivery.commitOwned(ticket, std::move(published), next);
                                    })) {
                                    leased = std::move(next);
                                    continue;
                                }
                            }
                        }
                    } catch (...) {
                        // Work that threw before mark can remain escrowed; a possible native call cannot be replayed.
                    }
                    cleanup(nativeCallStarted || knownBad);
                    return;
                }
                return;
            }
#endif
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
                if (!origin.matchesRecipient(*this, source, *pending, subId, selected)) return;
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
        if (is924 && wireId == 196) {
            // Never put a recipient's live position in the shared body cache.
            const auto boundPlayer = [&]() -> std::optional<AuthenticatedPlayerIdentity> {
                std::scoped_lock lock(mIngressMutex);
                if (std::this_thread::get_id() != mLatestLevelThread) return std::nullopt;
                const auto* record = recordLocked();
                const auto runtime = selected.recipientRuntimeId;
                if (!record || !runtime || !record->startGameForwarded || record->startGameRuntimeId != runtime ||
                    !record->authenticated_player || record->authenticated_player->runtime_id != runtime ||
                    !mSessions.isAuthenticated(record->identity.ownerKey, record->identity.connectionToken,
                                               selected.protocol)) return std::nullopt;
                return record->authenticated_player;
            };
            const auto projectLocks = [&] {
                const auto expected = boundPlayer();
                if (!expected) return false;
                const auto level = ll::service::getLevel();
                if (!level) return false;
                auto player = level->getRuntimePlayer(ActorRuntimeID{expected->runtime_id});
                if (!player || player->getClientSubId() != SubClientId::PrimaryClient ||
                    player->getRuntimeID().rawID != expected->runtime_id ||
                    player->getUuid().asString() != expected->uuid ||
                    !native::matchesSessionIdentity(player->getNetworkIdentifier(), selected.connection_identity))
                    return false;
                const auto pos = player->getPosition();
                return boundPlayer() == expected &&
                       ProjectPositionedInputLocks(selected.protocol, body, {pos.x, pos.y, pos.z}, target);
            };
            try {
                if (!projectLocks()) { omit(); return; }
            } catch (...) { omit(); return; }
#if MAGICSTAR_MANAGED_RAKNET_LAB
            const bool clear = target.front() == '\0';
#endif
            if (!send(packet, std::move(target))) return;
#if MAGICSTAR_MANAGED_RAKNET_LAB
            static native::LegacyPacketObservation locked, cleared;
            (clear ? cleared : locked).note(getSelf(), selected.protocol, wireId,
                clear ? "positioned_input_clear_submitted" : "positioned_input_lock_submitted");
#endif
            return;
        }
        const P975NativeIdentifierPolicy identifiers{selected.p944_item_binding.get(), [](const void* context, P975NativeIdentifierKind kind, std::string_view name) {
            return context && kind == P975NativeIdentifierKind::Item && static_cast<const P944ItemBinding*>(context)->ContainsName(name);
        }};
        if (is924 && (wireId == 26 || wireId == 36 || wireId == 43 || wireId == 46 || wireId == 56 ||
                      wireId == 86 || wireId == 303)) {
            if (ConvertP2225PositionPacketToP924(wireId, body, target)) (void)send(packet, std::move(target));
            else omit();
        } else if (p121 && selected.protocol <= 844 && wireId == 149) {
            if (ConvertP2225ArmorDamageToP121(selected.protocol, body, target)) (void)send(packet, std::move(target));
            else omit();
        } else if (p121 && selected.protocol <= 712 && wireId == 138) {
            if (ConvertP2225EmoteToP712(body, target)) (void)send(packet, std::move(target));
            else omit();
        } else if (p121 && selected.protocol <= 827 && wireId == 72) {
            if (ConvertP2225GameRulesToEarlyP121(body, target)) (void)send(packet, std::move(target));
            else omit();
        } else if (earlyP121 && (wireId == 161 || (wireId == 308 && selected.protocol <= 776))) {
            const bool converted = wireId == 161 ? ConvertP2225MoveCorrectionToEarlyP121(body, target, selected.protocol) :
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
        } else if (wireId != 119 && wireId != 27 &&
            (ValidateP975NativeBootstrapBody(wireId, body, identifiers) || ValidateP975NativeGameplayBody(wireId, body))) {
            if (current()) (void)invoke(packet);
        } else {
            const bool reuse = cache.cache && (native::CacheLegacyNotification(id, !!selected.p944_item_binding) ||
                                               (p121 && id == Id::AvailableActorIDList));
            if (auto shared = reuse ? cache.find() : nullptr) {
                (void)send(packet, {}, std::move(shared));
            } else if (is924 ? ConvertNotification<Legacy924Or944::P924>(id, body, target, selected.p944_item_binding,
                                   selected.protocol, selected.recipientRuntimeId)
                             : ConvertNotification<Legacy924Or944::P944>(id, body, target, selected.p944_item_binding,
                                   selected.protocol, selected.recipientRuntimeId)) {
#if MAGICSTAR_MANAGED_RAKNET_LAB
                if (id == Id::LevelSoundEvent && InventoryObservationEnabled()) {
                    packet_adapters::detail::P2225LevelSoundEventView sound;
                    if (packet_adapters::detail::ReadP2225LevelSoundEvent(body, sound) == SoundConversionStatus::Converted &&
                        sound.sound_name == "item.shield.block") {
                        static native::LegacyPacketObservation shield;
                        shield.note(getSelf(), selected.protocol, wireId, "shield_block_sound_converted");
                    }
                }
#endif
                auto converted = reuse ? cache.remember(target) : nullptr;
                (void)send(packet, std::move(target), std::move(converted));
            } else if (EssentialP944Notification(id)) reject();
            else omit();
        }
    } catch (...) { reject(); }
}

} // namespace magicstar
#endif
