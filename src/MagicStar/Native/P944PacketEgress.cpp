#include "MagicStar/MagicStar.h"
#include <fstream>

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/BlockRegistrySnapshot.h"
#include "MagicStar/Native/DiagnosticEnvironment.h"
#include "MagicStar/PacketAdapters/P120/P120PlainTitle.h"
#include "MagicStar/Native/P120SpawnTerrainWitness.h"
#include "MagicStar/PacketAdapters/P120/P120OrdinaryGroundDelivery.h"
#include "MagicStar/PacketAdapters/P120/P120Pre662Movement.h"
#include "MagicStar/PacketAdapters/P120/P120OlderChat.h"
#include "MagicStar/Native/P120ShortReadOnlyTerrain.h"
#include "MagicStar/PacketAdapters/P120/P618BootstrapDirectories.h"
#include "MagicStar/PacketAdapters/P120/P618ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P120/P618CreativeContent.h"
#include "MagicStar/PacketAdapters/P120/P618InitialWorld.h"
#include "MagicStar/PacketAdapters/P120/P618InventoryDisplay.h"
#include "MagicStar/PacketAdapters/P120/P622BootstrapDirectories.h"
#include "MagicStar/PacketAdapters/P120/P622ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P120/P622CreativeContent.h"
#include "MagicStar/PacketAdapters/P120/P622InitialWorld.h"
#include "MagicStar/PacketAdapters/P120/P622InventoryDisplay.h"
#include "MagicStar/PacketAdapters/P120/P630BootstrapDirectories.h"
#include "MagicStar/PacketAdapters/P120/P630ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P120/P630CreativeContent.h"
#include "MagicStar/PacketAdapters/P120/P630InitialWorld.h"
#include "MagicStar/PacketAdapters/P120/P630InventoryDisplay.h"
#include "MagicStar/PacketAdapters/P120/P649BootstrapDirectories.h"
#include "MagicStar/PacketAdapters/P120/P649ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P120/P649CreativeContent.h"
#include "MagicStar/PacketAdapters/P120/P649InitialWorld.h"
#include "MagicStar/PacketAdapters/P120/P649InventoryDisplay.h"
#include "MagicStar/PacketAdapters/P120/P649ReadOnlyLeafTerrain.h"
#include "MagicStar/PacketAdapters/P120/P662ActorDirectory.h"
#include "MagicStar/PacketAdapters/P120/P662ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P120/P662CraftingDisplay.h"
#include "MagicStar/PacketAdapters/P120/P662CreativeContent.h"
#include "MagicStar/PacketAdapters/P120/P662InitialWorld.h"
#include "MagicStar/PacketAdapters/P120/P662Movement.h"
#include "MagicStar/PacketAdapters/P120/P662InventoryDisplay.h"
#include "MagicStar/PacketAdapters/P120/P662ReadOnlyLeafTerrain.h"
#include "MagicStar/Runtime/P120InventoryDisplayDelivery.h"
#include "MagicStar/PacketAdapters/P120/P671BiomeDefinitions.h"
#include "MagicStar/PacketAdapters/P120/P671BootstrapRoutes.h"
#include "MagicStar/PacketAdapters/P120/P671Chat.h"
#include "MagicStar/PacketAdapters/P120/P671CraftingDisplay.h"
#include "MagicStar/PacketAdapters/P120/P671CreativeContent.h"
#include "MagicStar/PacketAdapters/P120/P671EquipmentDisplay.h"
#include "MagicStar/PacketAdapters/P120/P671GroundDelivery.h"
#include "MagicStar/PacketAdapters/P120/P671InitialWorld.h"
#include "MagicStar/PacketAdapters/P120/P671LevelChunk.h"
#include "MagicStar/PacketAdapters/P120/P671PostPackControl.h"
#include "MagicStar/PacketAdapters/P120/P671ReadOnlyVisualTerrain.h"
#include "MagicStar/PacketAdapters/P120/P671Terrain.h"
#include "mc/world/level/biome/Biome.h"
#include "mc/world/level/biome/registry/BiomeRegistry.h"
#include "mc/network/packet/LevelChunkPacket.h"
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
#include "MagicStar/PacketAdapters/P121/P685Notifications.h"
#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"
#include "MagicStar/PacketAdapters/P121/P121Camera.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/PacketAdapters/P121/P121Trade.h"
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


// The four early protocols each publish a single known mode. The
// binding member is typed for the selected family. authorizedRecord must
// check the captured generation, native authentication and registry pin
// under the ingress lock, not just the version number.
template<class Record, class Binding, class Mode, class Lookup,
         class Full, class Slot, class Equipment, class Submit>
[[nodiscard]] P120InventoryDisplayDelivery ForwardP120EarlyInventoryDisplay(
    std::mutex& mutex, std::uint32_t packetId, std::string_view body, Lookup authorizedRecord,
    const Binding* Record::*bindingMember, Mode mode,
    Full writeFull, Slot writeSlot, Equipment writeEquipment, Submit submit) {
    using View = P120InventoryDisplaySelection<Binding, Mode>;
    const auto lookup = [&]() -> View {
        auto* record = authorizedRecord();
        if (!record || !(record->*bindingMember)) return {};
        return {record->*bindingMember, &record->p120EarlyMainInventory, record->startGameRuntimeId, mode};
    };
    return DeliverP120BoundInventoryDisplay(mutex, packetId, body, lookup,
        writeFull, writeSlot, writeEquipment, submit);
}

// Caller has matched an actual native #2 PlayerSpawn. Lookup must only
// return the original authenticated peer under the ingress lock.
template<class Lookup, class Prefix, class Submit>
[[nodiscard]] P120SpawnReservation ForwardP120ActualNativeSpawn(
    std::mutex& mutex, Lookup current, Prefix prefixReady, Submit submit) {
    {
        std::scoped_lock lock(mutex);
        auto* record = current();
        if (!record) return P120SpawnReservation::NoPeer;
        const auto decision = record->p120Pre662Spawn.reserveActualSpawn(prefixReady(*record));
        if (decision != P120SpawnReservation::Reserved) return decision;
    }
    const auto submitted = submit();
    {
        std::scoped_lock lock(mutex);
        if (auto* record = current()) record->p120Pre662Spawn.finishActualSpawn(submitted);
    }
    return P120SpawnReservation::Reserved;
}

[[nodiscard]] constexpr bool IsP120Pre662SelfMovementPacket(Id id) noexcept {
    static_assert(static_cast<std::uint32_t>(Id::MovePlayer) == 19 &&
                  static_cast<std::uint32_t>(Id::SetActorMotion) == 40 &&
                  static_cast<std::uint32_t>(Id::CorrectPlayerMovePredictionPacket) == 161);
    return id == Id::MovePlayer || id == Id::SetActorMotion || id == Id::CorrectPlayerMovePredictionPacket;
}

enum class P120SelfMovementDelivery { Omit, Submitted, Unrepresentable };

template<class Runtime, class Submit>
[[nodiscard]] P120SelfMovementDelivery ForwardP120Pre662SelfMovement(
    std::mutex& mutex, std::uint32_t protocol, Id id, std::string_view body, Runtime currentRuntime, Submit submit) {
    if (!IsP120Pre662SelfMovementPacket(id) || !HasP120Pre662ProvenPlayerCorrection(protocol))
        return P120SelfMovementDelivery::Omit;
    std::uint64_t runtime = 0;
    {
        std::scoped_lock lock(mutex);
        runtime = currentRuntime();
    }
    if (!runtime) return P120SelfMovementDelivery::Omit;
    if (id != Id::CorrectPlayerMovePredictionPacket) {
        std::size_t offset = 0;
        if (wire::readVarUInt<std::uint64_t>(body, offset) != runtime)
            return P120SelfMovementDelivery::Omit; // Never turn another actor's packet into this player's motion.
    }
    std::string projected;
    const bool converted = id == Id::MovePlayer ? ProjectP2225SelfMoveToP120Pre662(protocol, body, runtime, projected)
        : id == Id::SetActorMotion ? ProjectP2225SelfMotionToP120Pre662(protocol, body, runtime, projected)
                                  : ProjectP2225PlayerCorrectionToP120Pre662(protocol, body, projected);
    if (!converted) return P120SelfMovementDelivery::Unrepresentable;
    {
        std::scoped_lock lock(mutex);
        if (currentRuntime() != runtime) return P120SelfMovementDelivery::Omit;
    }
    return submit(std::move(projected)) ? P120SelfMovementDelivery::Submitted : P120SelfMovementDelivery::Omit;
}

template<class Current, class Submit>
void ForwardP120NativePlainChat(std::mutex& mutex, int protocol, std::string_view body,
                               Current current, Submit submit) {
    {
        std::scoped_lock lock(mutex);
        if (!current()) return;
    }
    std::string projected;
    if (!ProjectP2225ChatToP120Older(protocol, body, projected)) return;
    {
        std::scoped_lock lock(mutex);
        if (!current()) return;
    }
    // Original BDS selected this recipient and chose the moderated text.
    (void)submit(std::move(projected));
}

template<class Find, class NativeInitialized, class Send>
void ForwardP120NativePlainTitle(std::mutex& mutex, std::uint32_t protocol, Packet const& packet,
                                Find find, NativeInitialized initialized, Send send) noexcept {
    try {
        const auto currentPlayer = [&]() -> std::optional<P2168StartGameIdentity> {
            std::scoped_lock lock(mutex);
            const auto* record = find();
            if (!record || !initialized(*record) || !record->startGamePlayerUniqueId) return std::nullopt;
            return P2168StartGameIdentity{record->startGameRuntimeId, *record->startGamePlayerUniqueId};
        };
        const auto player = currentPlayer();
        if (!player) return;

        BinaryStream stream;
        packet.write(stream);
        std::string projected;
        if (!ProjectP2225PlainTitleToP120(protocol, stream.mBuffer, projected)) return;
        const P1001BodyPacket framed(packet, std::move(projected));
        // Do not carry an optional display across a recycled connection or
        // StartGame actor. Never invoke the native hook under the ledger lock.
        if (currentPlayer() == player) send(framed);
    } catch (...) {
        // Optional display only; a withheld or unrepresentable title is not a
        // world-bootstrap failure. Never fall back to the raw native body.
    }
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

bool MatchesNativeStartGame(std::string_view target, StartGamePacket const& packet,
                            const P975StartGameSourceMetadata& metadata) {
    detail::StartGameCursor cursor(target);
    const auto uniqueId = cursor.signed64();
    const auto runtimeId = cursor.var64();
    return cursor.valid() && uniqueId == packet.mEntityId.get().rawID && runtimeId == packet.mRuntimeId.get().rawID &&
        metadata.checksum == static_cast<std::uint64_t>(packet.mServerBlockTypeRegistryChecksum) &&
        metadata.hashes == static_cast<bool>(packet.mBlockNetworkIdsAreHashes) &&
        metadata.client_generation == static_cast<bool>(packet.mServerEnabledClientSideGeneration) &&
        metadata.block_properties == packet.mBlockProperties.get().size();
}

bool ConvertStartGame(std::string_view body, StartGamePacket const& packet, std::string& target, int protocol,
                      std::string_view embeddedItems = {}) {
    P975StartGameSourceMetadata metadata;
    const auto status = protocol == 924 ? ConvertP2225VanillaStartGameToP924(body, target, metadata, native::Sha256Lowercase) :
        protocol == 944 ? ConvertP2225VanillaStartGameToP944(body, target, metadata, native::Sha256Lowercase) :
        ConvertP2225VanillaStartGameToP121(body, target, metadata, protocol, native::Sha256Lowercase, embeddedItems);
    return status == StartGameConversionStatus::Converted && MatchesNativeStartGame(target, packet, metadata);
}

template<class Lookup>
[[nodiscard]] bool CheckP120VanillaBiomeRegistry(Level const& level, Lookup lookup) {
    P671NativeBiomeCheck registry;
    for (const auto& [_, biome] : level.getBiomeRegistry().mBiomesByName.get()) {
        if (!biome || !registry.accept(biome->mHash.get().getString(), biome->mId.get().mValue, lookup)) return false;
    }
    return registry.complete();
}

[[nodiscard]] bool CheckP671VanillaBiomeRegistry(Level const& level) {
    return CheckP120VanillaBiomeRegistry(level, FindP671BiomeId);
}

[[nodiscard]] bool ProjectP671LabNotification(Id id, std::string_view body, std::string& target) {
    using Status = P2225ChunkConversionStatus;
    const auto wireId = static_cast<std::uint32_t>(id);
    switch (id) {
    case Id::AvailableActorIDList:
        return ProjectP2225P671ActorDirectory(body, target);
    case Id::BiomeDefinitionList: {
        std::string checked;
        // Check the complete native, non-generating schema before replacing
        // the body with the pinned 671 vanilla directory. The actual send
        // also requires the current, checked native world and session.
        if (ConvertP2225ServerBiomesToP944(body, checked) != P944BiomeStatus::Converted) return false;
        target.assign(P671BiomeDefinitionBody());
        return true;
    }
    case Id::FullChunkData: return ConvertP2225LevelChunkToP671(body, target) == Status::Converted;
    case Id::SubChunkPacket: return ConvertP2225SubChunkToP671(body, target) == Status::Converted;
    case Id::UpdateBlock: return ConvertP2225BlockUpdateToP671(body, target) == Status::Converted;
    case Id::Text: return ConvertP2225TextToP671(body, target);
    case Id::CorrectPlayerMovePredictionPacket: return ProjectP2225PlayerCorrectionToP671(body, target);
    default: return ProjectP2225P671WorldControl(wireId, body, target);
    }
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
[[nodiscard]] bool ProbeP120NativeLevelChunk(int protocol) {
    const auto packet = MinecraftPackets::createPacket(Id::FullChunkData);
    if (!packet) return false;
    auto& chunk = static_cast<LevelChunkPacket&>(*packet);
    chunk.mPos.get() = ChunkPos{-2, 3};
    chunk.mDimensionId.get() = DimensionType{0};
    chunk.mSubChunksCount = 0U;
    chunk.mClientRequestSubChunkLimit.get() = 3;
    chunk.mCacheEnabled = false;
    chunk.mCacheMetadata.get().clear();
    chunk.mIsChunkInTickRange = false;
    chunk.mIsClientPacket = false;
    chunk.mIsClientBiomeUpdate = false;
    auto& payload = chunk.mSerializedChunk.get();
    payload.assign("\x01\x02", 2); // Singleton plains, then 23 copies, no border or NBT.
    payload.append(23, static_cast<char>(0xff));
    payload.push_back('\0');
    BinaryStream source;
    chunk.write(source);
    std::string converted;
    using Status = P2225ChunkConversionStatus;
    switch (protocol) {
    case 622: return ConvertP2225LevelChunkToP622(source.mBuffer, converted, P622TerrainNetworkIds::StateHashes) == Status::Converted;
    case 630: return ConvertP2225LevelChunkToP630(source.mBuffer, converted, P630TerrainNetworkIds::StateHashes) == Status::Converted;
    case 649: return ConvertP2225LevelChunkToP649(source.mBuffer, converted, P649TerrainNetworkIds::PaletteOrdinals) == Status::Converted;
    case 662: return ConvertP2225LevelChunkToP662(source.mBuffer, converted) == Status::Converted;
    case 671: break;
    default: return false;
    }
    constexpr std::string_view expectedHeader{"\x03\x06\x00\xfe\xff\xff\xff\x0f\x02\x00\x00\x1a", 12};
    return ProjectP671LabNotification(Id::FullChunkData, source.mBuffer, converted) &&
           converted.starts_with(expectedHeader) &&
           std::string_view(converted).substr(expectedHeader.size()) == payload;
}

bool ProbeP120Pack(Id id, auto project, std::size_t expectedSize) {
    auto packet = MinecraftPackets::createPacket(id);
    auto decoded = MinecraftPackets::createPacket(id);
    if (!packet || !decoded || packet->getId() != id || decoded->getId() != id) return false;
    BinaryStream source;
    packet->write(source);
    ReadOnlyBinaryStream input(std::string_view(source.mBuffer), false);
    if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != source.mBuffer.size()) return false;
    BinaryStream roundtrip;
    decoded->write(roundtrip);
    std::string projected;
    return roundtrip.mBuffer == source.mBuffer && project(source.mBuffer, projected) && projected.size() == expectedSize;
}

bool ProbeP120LoadingControls() {
    const auto roundTrip = [](Id id, std::string_view body) {
        auto packet = MinecraftPackets::createPacket(id);
        if (!packet || packet->getId() != id) return false;
        ReadOnlyBinaryStream input(body, false);
        if (!packet->_read(input) || input.mHasOverflowed || input.mReadPointer != body.size()) return false;
        BinaryStream encoded;
        packet->write(encoded);
        return encoded.mBuffer == body;
    };
    // Exercise real native readers and writers without constructing a player or sending a packet.
    const std::string position("\0\0\xa0\x3f\0\0\x20\x40\0\0\x70\xc0", 12);
    const std::string actor("\xac\x02", 2);
    const auto ready = position + '\1' + actor;
    const auto reply = position + '\2' + actor;
    return roundTrip(Id::Respawn, position + std::string(2, '\0')) &&
           roundTrip(Id::Respawn, ready) && IsP120ServerRespawn(ready, 300) &&
           roundTrip(Id::Respawn, reply) && ValidateAnnouncedPlayerRequest(45, reply, 300) &&
           roundTrip(Id::SetLocalPlayerAsInit, actor) && ValidateAnnouncedPlayerRequest(113, actor, 300);
}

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
                       delta->removedBlocks.data() == otherDelta->removedBlocks.data() &&
                       delta->renamedBlockStates.data() == otherDelta->renamedBlockStates.data();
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
        if (P120ReadinessBit(protocols.front())) {
            if (!ProbeP120LoadingControls()) {
                mod.getLogger().warn("MagicStar p120_loading stage=native_controls_rejected");
                return 0;
            }
            // A factory-default packet has no actor. Exercise a nonzero identity
            // and a vanilla survival world without binding a real player.
            auto& settings = start.mSettings.get();
            settings.mGameType = GameType::Survival;
            settings.mGameDifficulty = SharedTypes::Legacy::Difficulty::Normal;
            settings.mIsHardcore = false;
            settings.mDefaultSpawn.get() = BlockPos{-23, -32, 18};
            settings.mTexturePacksRequired = false;
            start.mEntityGameType = GameType::Survival;
            start.mEntityId->rawID = -306;
            start.mServerEnabledClientSideGeneration = false;
        }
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
            if (P120ReadinessBit(protocol) && protocol != 671) {
                const auto items = SerializeNativeItemRegistry(*level);
                if (!items) continue;
                const auto verify = [&](auto& bodies, auto prepare, auto bind, auto biome, auto info, auto stack) {
                    const auto status = prepare(source.mBuffer, bodies, native::Sha256Lowercase);
                    const bool world = status == StartGameConversionStatus::Converted &&
                        bodies.startGame.nativeRuntimeId == start.mRuntimeId->rawID &&
                        bodies.startGame.publishedBlockIdsAreHashes == (protocol != 649) &&
                        !bodies.itemComponents.empty();
                    const bool catalogue = world && bind(*items, bodies.startGame.embeddedItems, native::Sha256Lowercase);
                    const bool registry = CheckP120VanillaBiomeRegistry(*level, biome);
                    const bool packs = ProbeP120Pack(Id::ResourcePacksInfo, info, protocol == 662 ? 9 : 8) &&
                        ProbeP120Pack(Id::ResourcePackStack, stack, 16);
                    const bool column = ProbeP120NativeLevelChunk(protocol);
                    if (world && catalogue && registry && packs && column) ready |= 1U << i;
                    else mod.getLogger().warn("MagicStar p{}_contract status={} world={} catalogue={} biomes={} packs={} column={}",
                        protocol, static_cast<int>(status), world, catalogue, registry, packs, column);
                };
                switch (protocol) {
                case 622: {
                    P622InitialWorldBodies bodies;
                    verify(bodies, PrepareP622InitialWorld, BindP622VanillaCatalogue, FindP622BiomeId,
                        ProjectP2225ResourcePacksInfoToP622, ProjectP2225ResourcePackStackToP622);
                    break;
                }
                case 630: {
                    P630InitialWorldBodies bodies;
                    verify(bodies, PrepareP630InitialWorld, BindP630VanillaCatalogue, FindP630BiomeId,
                        ProjectP2225ResourcePacksInfoToP630, ProjectP2225ResourcePackStackToP630);
                    break;
                }
                case 649: {
                    P649InitialWorldBodies bodies;
                    verify(bodies, [](auto&& body, auto& out, auto digest) {
                        return PrepareP649InitialWorld(body, out, digest, P649TerrainNetworkIds::PaletteOrdinals);
                    }, BindP649VanillaCatalogue, FindP649BiomeId,
                        ProjectP2225ResourcePacksInfoToP649, ProjectP2225ResourcePackStackToP649);
                    break;
                }
                case 662: {
                    P662InitialWorldBodies bodies;
                    verify(bodies, PrepareP662InitialWorld, BindP662VanillaCatalogue, FindP671BiomeId,
                        ProjectP2225ResourcePacksInfoToP662, ProjectP2225ResourcePackStackToP662);
                    break;
                }
                }
                continue;
            }
            if (protocol == 671) {
                const bool biomes = CheckP671VanillaBiomeRegistry(*level);
                P671InitialWorldBodies bodies;
                const bool initial = PrepareP671InitialWorld(source.mBuffer, native::Sha256Lowercase, bodies) &&
                    MatchesNativeStartGame(bodies.startGame, start, bodies.source);
                // Check these signed hash IDs against the actually loaded,
                // verified native registry, not the caller's guess at an ID.
                constexpr std::array requiredTerrain{0xdbf44120U, 0x80310e21U, 0xde3128b4U};
                const bool basicTerrain = std::ranges::all_of(requiredTerrain, [&](auto hash) {
                    const auto state = std::ranges::find(snapshot->states, hash, [](const auto& row) { return row.rawHash; });
                    return state != snapshot->states.end() && ProjectP2225TerrainToP671(state->networkId) == hash;
                });
                const auto chunk = MinecraftPackets::createPacket(Id::SubChunkPacket);
                const bool column = ProbeP120NativeLevelChunk(protocol);
                const bool packs = ProbeP120Pack(Id::ResourcePacksInfo, ProjectP2225ResourcePacksInfoToP671, 9) &&
                    ProbeP120Pack(Id::ResourcePackStack, ProjectP2225ResourcePackStackToP671, 17);
                BinaryStream chunkSource;
                if (chunk) chunk->write(chunkSource);
                const bool sections = chunk && ProjectP671LabNotification(Id::SubChunkPacket, chunkSource.mBuffer, target);
                if (!biomes || !initial || !basicTerrain || !column || !sections || !packs) {
                    mod.getLogger().warn("MagicStar p671_contract biomes={} count={} initial={} terrain={} column={} sections={} packs={}",
                        biomes, level->getBiomeRegistry().mBiomesByName.get().size(), initial, basicTerrain, column, sections, packs);
                    continue;
                }
                ready |= 1U << i;
                continue;
            }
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

bool native::probeP2225ToP120InitialWorld(ll::mod::NativeMod& mod, int protocol) {
    return P120ReadinessBit(protocol) && ValidateBootstraps(mod, std::array{protocol}) != 0;
}

MagicStar::IngressRecord* MagicStar::FindP618Or622PackRecordLocked(const LatestConnectionSelection& selected) {
    static_assert(UsesP618Bootstrap(kP618Protocol) && UsesP622Bootstrap(kP622Protocol));
    if (!UsesP618Or622Bootstrap(selected.protocol)) return nullptr;
    auto* record = FindLegacyWorldRecord(selected.connection_identity, selected);
    if (!record || record->transport != NetworkIdentifier::Type::RakNet) return nullptr;
    const auto session = mSessions.lookup(record->identity.ownerKey);
    if (!session || session->protocol != selected.protocol ||
        session->connectionToken != record->identity.connectionToken ||
        (session->state != SessionState::LoginForwarded && session->state != SessionState::Authenticated))
        return nullptr;
    return record;
}

bool MagicStar::HasP618Or622AuthenticatedWorldLocked(const IngressRecord& record) {
    if (!UsesP618Or622Bootstrap(record.protocol) || record.transport != NetworkIdentifier::Type::RakNet) return false;
    const bool packConfirmed = UsesP618Bootstrap(record.protocol) ? record.p618ResourcePacks.stackConfirmed()
                                                                 : record.p622ResourcePacks.stackConfirmed();
    return packConfirmed && record.p618Or622HashedStartGamePairSubmitted &&
           record.startGameForwarded && record.startGameRuntimeId != 0 &&
           record.authenticated_player && record.authenticated_player->runtime_id == record.startGameRuntimeId &&
           mSessions.isAuthenticated(record.identity.ownerKey, record.identity.connectionToken, record.protocol);
}

void MagicStar::SendP618Or622Packet(NetworkIdentifier const& source, Packet const& packet, SubClientId subId,
                              LatestConnectionSelection const& selected, native::PacketSend const& origin) {
    const bool p618 = UsesP618Bootstrap(selected.protocol);
    const auto recordLocked = [&] { return FindP618Or622PackRecordLocked(selected); };
    const auto withPack = [p618](auto& record, auto operation) {
        return p618 ? operation(record.p618ResourcePacks) : operation(record.p622ResourcePacks);
    };
    const auto current = [&] {
        if (!native::matchesSessionIdentity(source, selected.connection_identity)) return false;
        std::scoped_lock lock(mIngressMutex);
        return recordLocked() != nullptr;
    };
    if (subId != SubClientId::PrimaryClient || packet.mSenderSubId != SubClientId::PrimaryClient ||
        isStopping() || !current()) return;
    const auto id = packet.getId();
    const auto wireId = static_cast<std::uint32_t>(id);
    static_assert(static_cast<std::uint32_t>(Id::Text) == kP120OlderChatPacketId);
    const bool plainChat = id == Id::Text;
    const auto pack = P671PackServerKind(wireId); // Shared packet IDs, not the newer packet bodies.
    const auto actors = id == Id::AvailableActorIDList;
    const auto biomes = id == Id::BiomeDefinitionList;
    static_assert(static_cast<std::uint32_t>(Id::AvailableActorIDList) == kP622AvailableActorIdentifiersPacketId);
    static_assert(static_cast<std::uint32_t>(Id::BiomeDefinitionList) == kP622BiomeDefinitionListPacketId);
    static_assert(static_cast<std::uint32_t>(Id::ItemRegistryPacket) == kP622ItemComponentPacketId);
    static_assert(static_cast<std::uint32_t>(Id::StartGame) == kP622StartGamePacketId);
    static_assert(kP618StartGamePacketId == kP622StartGamePacketId &&
                  kP618ItemComponentPacketId == kP622ItemComponentPacketId &&
                  kP618AvailableActorIdentifiersPacketId == kP622AvailableActorIdentifiersPacketId &&
                  kP618BiomeDefinitionListPacketId == kP622BiomeDefinitionListPacketId);
    static_assert(static_cast<std::uint32_t>(Id::CreativeContent) == kP622CreativeContentPacketId);
    static_assert(static_cast<std::uint32_t>(Id::FullChunkData) == kP622LevelChunkPacketId);
    static_assert(static_cast<std::uint32_t>(Id::SubChunkPacket) == kP622SubChunkPacketId);
    static_assert(kP618CreativeContentPacketId == kP622CreativeContentPacketId);
    static_assert(kP618LevelChunkPacketId == kP622LevelChunkPacketId && kP618SubChunkPacketId == kP622SubChunkPacketId);
    const bool terrain = p618 ? IsP618TerrainBootstrapPacket(wireId) : IsP622TerrainBootstrapPacket(wireId);
    const bool creative = id == Id::CreativeContent;
    const bool inventory = IsP120BoundInventoryDisplayPacket(wireId);
    const bool movement = IsP120Pre662SelfMovementPacket(id);
    static native::LegacyPacketObservation p618Observation, p622Observation;
    const auto note = [&](const char* stage) {
        (p618 ? p618Observation : p622Observation).note(getSelf(), selected.protocol, wireId, stage);
    };
    const auto reject = [&](const char* stage) {
        note(stage);
        rejectLatestStartGame(source, subId, selected);
    };
    const auto visualOptions = native::P120ReadOnlyVisualsRequested(selected.protocol);
    const bool readOnlyPreviewRequested = visualOptions.enabled();
    const auto withholdPreview = [&](bool onlyPendingOrVisible = false) {
        return native::WithholdP120ShortLeafPreview(readOnlyPreviewRequested, mIngressMutex, recordLocked, onlyPendingOrVisible);
    };
    if (wireId > 0x3ffU) {
        if (withholdPreview(true)) reject("short_leaf_unknown_terrain_transition");
        return;
    }

    try {
        if (id == Id::ServerToClientHandshake) {
            // Do not serialize or inspect #3. BDS sends the original crypto packet.
            bool permitted = false;
            {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = recordLocked()) {
                    permitted = withPack(*record, [](auto& state) { return state.beginNativeHandshakeSend(); });
                }
            }
            if (!permitted) { reject("short_bootstrap_native_handshake_order"); return; }
            if (current()) origin(source, packet, subId);
            return;
        }
        if (!pack && !plainChat && !actors && !biomes && !terrain && !creative && !inventory && !movement && id != Id::StartGame && id != Id::ItemRegistryPacket) {
            const bool worldReset = wireId == 45U || wireId == 61U;
            if (withholdPreview(!worldReset)) {
                reject("short_leaf_unknown_terrain_transition");
                return;
            }
            note("short_bootstrap_outside_bootstrap_prefix");
            return;
        }
        BinaryStream stream;
        packet.write(stream);
        const auto body = std::string_view(stream.mBuffer);
        const auto send = [&](Packet const& description, std::string bytes) {
            if (!current()) return false;
            const P1001BodyPacket framed(description, std::move(bytes));
            origin(source, framed, subId);
            return true;
        };

        // The pinned 618 and 622 codecs agree on the BE32 PlayStatus values.
        // No spawn is produced or forwarded from this partial path.
        if (plainChat) {
            ForwardP120NativePlainChat(mIngressMutex, selected.protocol, body,
                [&] {
                    const auto* record = recordLocked();
                    return record && HasP120OlderNativeChatWorldLocked(*record);
                },
                [&](std::string legacy) { return send(packet, std::move(legacy)); });
            return;
        }

        if (id == Id::PlayStatus && body.size() == 4 &&
            body.substr(0, 3) == std::string_view("\0\0\0", 3)) {
            const auto status = static_cast<std::uint8_t>(body.back());
            if (IsP671NativePlayerSpawn(body)) {
                const auto decision = ForwardP120ActualNativeSpawn(mIngressMutex,
                    [&]() -> IngressRecord* {
                        auto* record = recordLocked();
                        return record && HasP618Or622AuthenticatedWorldLocked(*record) ? record : nullptr;
                    },
                    [](const IngressRecord& record) {
                        using Directory = IngressRecord::P618Or622DirectoryPhase;
                        return record.p618Or622NativeRegistryObserved &&
                            record.p618Or622ActorDirectory == Directory::Submitted &&
                            record.p618Or622BiomeDirectory == Directory::Submitted &&
                            record.p618Or622CreativeCatalogue == Directory::Submitted;
                    },
                    [&] { return send(packet, std::string(body)); });
                if (decision == P120SpawnReservation::PrefixIncomplete) reject("short_bootstrap_native_spawn_prerequisites");
                return;
            }
            if (status == 1 || status == 2 || (status >= 4 && status <= 9)) {
                (void)send(packet, std::string(body));
                return;
            }
        }
        if (pack) {
            std::string target;
            bool allowed = false;
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = recordLocked();
                if (!record) return;
                allowed = withPack(*record, [&](auto& state) { return state.prepareNativeSend(*pack, body, target); });
            }
            if (!allowed) { reject("short_bootstrap_pack_profile_or_order"); return; }
            if (!send(packet, std::move(target))) reject("short_bootstrap_pack_send");
            return;
        }
        if (id == Id::ItemRegistryPacket) {
            // Same ID, incompatible modern packet. Never send that body.
            if (native::Sha256Lowercase(body) != detail::kP944NativeItemRegistrySha256) {
                reject("short_bootstrap_native_item_registry_unverified");
                return;
            }
            {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = recordLocked(); record &&
                    withPack(*record, [](auto const& state) { return state.stackConfirmed(); }))
                    record->p618Or622NativeRegistryObserved = true;
            }
            return;
        }
        if (id == Id::StartGame) {
            const auto& start = static_cast<const StartGamePacket&>(packet);
            if (static_cast<bool>(start.mServerEnabledClientSideGeneration) ||
                !static_cast<bool>(start.mBlockNetworkIdsAreHashes)) {
                reject("short_bootstrap_native_world_generation_or_block_mode_unverified");
                return;
            }
            const P2168StartGameIdentity owner{start.mRuntimeId.get().rawID, start.mEntityId.get().rawID};
            bool packComplete = false;
            {
                std::scoped_lock lock(mIngressMutex);
                const auto* record = recordLocked();
                if (!record) return;
                if (record->p618Or622HashedStartGamePairSubmitted && record->startGameForwarded &&
                    record->startGameRuntimeId == owner.runtime_id &&
                    record->startGamePlayerUniqueId == owner.unique_id) return;
                packComplete = withPack(*record, [](auto const& state) { return state.stackConfirmed(); });
            }
            if (!packComplete) { reject("short_bootstrap_start_game_order"); return; }

            const auto level = ll::service::getLevel();
            const auto items = level ? SerializeNativeItemRegistry(*level) : std::nullopt;
            const auto component = MinecraftPackets::createPacket(Id::ItemRegistryPacket);
            if (!items || native::Sha256Lowercase(*items) != detail::kP944NativeItemRegistrySha256 ||
                !component || component->getId() != Id::ItemRegistryPacket) {
                reject("short_bootstrap_native_start_registry");
                return;
            }
            const auto sendPair = [&](auto& projected, auto prepare) {
                if (prepare(body, projected, native::Sha256Lowercase) != StartGameConversionStatus::Converted) {
                    reject("short_bootstrap_start_game_profile");
                    return;
                }
                detail::StartGameCursor prefix(projected.startGame.body);
                const auto unique = prefix.signed64();
                const auto runtime = prefix.var64();
                if (!prefix.valid() || unique != owner.unique_id || runtime != owner.runtime_id ||
                    projected.startGame.nativeRuntimeId != owner.runtime_id ||
                    !projected.startGame.publishedBlockIdsAreHashes) {
                    reject("short_bootstrap_start_game_identity_or_block_mode");
                    return;
                }
                using World = P120EarlyStartGamePublication;
                World publication{p618 ? World::Profile::P618HashedPair : World::Profile::P622HashedPair};
                publication.readOnlyOverworldPreview = readOnlyPreviewRequested &&
                    static_cast<int>(start.mSettings.get().mSpawnSettings.get().dimension.get()) == 0;
                if (p618) {
                    publication.p618Catalogue = BindP618VanillaCatalogue(
                        *items, projected.startGame.embeddedItems, native::Sha256Lowercase);
                } else {
                    publication.p622Catalogue = BindP622VanillaCatalogue(
                        *items, projected.startGame.embeddedItems, native::Sha256Lowercase);
                }
                if (!(p618 ? publication.p618Catalogue != nullptr : publication.p622Catalogue != nullptr)) {
                    reject("short_bootstrap_catalogue");
                    return;
                }
                P2168StartGameReservation attempt{owner};
                const auto reserved = ReserveP2168StartGame(source, selected, attempt);
                if (reserved == P2168StartGameSend::Coalesced) return;
                if (reserved != P2168StartGameSend::Reserved) { reject("short_bootstrap_start_game_pair_send"); return; }
                const auto delivery = InvokeStartGame(
                    [&] { return send(packet, std::move(projected.startGame.body)); },
                    [&] { return send(*component, std::move(projected.itemComponents)) && current(); });
                CompleteP2168StartGame(source, selected, attempt, delivery,
                    publication);
            };
            if (p618) {
                P618InitialWorldBodies projected;
                sendPair(projected, PrepareP618InitialWorld);
            } else {
                P622InitialWorldBodies projected;
                sendPair(projected, PrepareP622InitialWorld);
            }
            return;
        }

        using Phase = IngressRecord::P618Or622DirectoryPhase;
        if (movement) {
            const auto result = ForwardP120Pre662SelfMovement(mIngressMutex,
                static_cast<std::uint32_t>(selected.protocol), id, body,
                [&]() -> std::uint64_t {
                    const auto* record = recordLocked();
                    return record && HasP120Pre662NativeMovementLocked(*record) ? record->startGameRuntimeId : 0;
                },
                [&](std::string projected) { return send(packet, std::move(projected)); });
            if (result == P120SelfMovementDelivery::Unrepresentable)
                reject("short_bootstrap_native_self_movement_unrepresentable");
            return;
        }

        if (inventory) {
            const auto authorizedRecord = [&]() -> IngressRecord* {
                auto* record = recordLocked();
                return record && HasP618Or622AuthenticatedWorldLocked(*record) &&
                    record->p618Or622NativeRegistryObserved ? record : nullptr;
            };
            const auto submit = [&](std::string projected) { return send(packet, std::move(projected)); };
            const auto status = p618
                ? ForwardP120EarlyInventoryDisplay(mIngressMutex, wireId, body, authorizedRecord,
                    &IngressRecord::p618Catalogue, P618TerrainNetworkIds::StateHashes,
                    ConvertP2225InventoryContentToP618, ConvertP2225InventorySlotToP618,
                    ConvertP2225EquipmentToP618, submit)
                : ForwardP120EarlyInventoryDisplay(mIngressMutex, wireId, body, authorizedRecord,
                    &IngressRecord::p622Catalogue, P622TerrainNetworkIds::StateHashes,
                    ConvertP2225InventoryContentToP622, ConvertP2225InventorySlotToP622,
                    ConvertP2225EquipmentToP622, submit);
            if (status == P120InventoryDisplayDelivery::Unrepresentable) note("short_bootstrap_native_inventory_omitted");
            return; // Outbound display only.
        }

        if (creative) {
            const auto submitCreative = [&](auto bindingSlot, auto convert, auto publishedMode) {
                using Binding = std::remove_cvref_t<decltype(std::declval<const IngressRecord&>().*bindingSlot)>;
                Binding catalogue = nullptr;
                {
                    std::scoped_lock lock(mIngressMutex);
                    auto* record = recordLocked();
                    if (!record || !HasP618Or622AuthenticatedWorldLocked(*record) ||
                        !record->p618Or622NativeRegistryObserved ||
                        record->p618Or622CreativeCatalogue != Phase::Pending) return;
                    catalogue = record->*bindingSlot;
                    if (!catalogue) return;
                    record->p618Or622CreativeCatalogue = Phase::Sending;
                }
                // No client writes are authorized by a read-only catalogue.
                std::string target;
                const auto status = convert(body, target, catalogue, publishedMode, nullptr);
                const bool submitted = status == P2225InventoryConversionStatus::Converted && send(packet, std::move(target));
                {
                    std::scoped_lock lock(mIngressMutex);
                    if (auto* record = recordLocked(); record && HasP618Or622AuthenticatedWorldLocked(*record) &&
                        record->*bindingSlot == catalogue && record->p618Or622CreativeCatalogue == Phase::Sending)
                        record->p618Or622CreativeCatalogue = submitted ? Phase::Submitted : Phase::Pending;
                }
                if (status != P2225InventoryConversionStatus::Converted) note("short_bootstrap_native_creative_omitted");
            };
            if (p618) {
                submitCreative(&IngressRecord::p618Catalogue, ConvertP2225CreativeContentToP618,
                               P618TerrainNetworkIds::StateHashes);
            } else {
                submitCreative(&IngressRecord::p622Catalogue, ConvertP2225CreativeContentToP622,
                               P622TerrainNetworkIds::StateHashes);
            }
            return;
        }
        if (terrain) {
            constexpr auto hashes618 = P618TerrainNetworkIds::StateHashes;
            constexpr auto hashes622 = P622TerrainNetworkIds::StateHashes;
            const auto projectTerrain = [&](std::string& target, P120UndimensionedChunkForm& form) {
                if (IsP120OrdinaryGroundTerrainPacket(wireId))
                    return p618 ? ProjectP2225P618ServerGroundTerrain(wireId, body, target, hashes618, &form)
                                : ProjectP2225P622ServerGroundTerrain(wireId, body, target, hashes622, &form);
                return p618 ? ProjectP2225TerrainBootstrapToP618(wireId, body, target, hashes618, &form)
                            : ProjectP2225TerrainBootstrapToP622(wireId, body, target, hashes622, &form);
            };
            if (readOnlyPreviewRequested && native::ForwardP120ShortLeafPreview(mIngressMutex, recordLocked,
                    [&](const IngressRecord& r) { return HasP618Or622AuthenticatedWorldLocked(r); },
                    [p618](const IngressRecord& r) -> const void* {
                        return p618 ? static_cast<const void*>(r.p618Catalogue) : static_cast<const void*>(r.p622Catalogue);
                    },
                    [](const IngressRecord& r) {
                        return r.p618Or622ActorDirectory == Phase::Submitted && r.p618Or622BiomeDirectory == Phase::Submitted;
                    },
                    &IngressRecord::p618Or622LevelChunkSubmitted, &IngressRecord::p618Or622RequestColumnSubmitted,
                    &IngressRecord::p618Or622SubChunkRequestForwarded, selected.protocol, wireId, body,
                    P120ShortPreviewPalette::StateHashes,
                    projectTerrain,
                    [&](std::string target) { return send(packet, std::move(target)); },
                    [&] { reject("short_read_only_terrain_withheld"); }, visualOptions)) return;
            bool witnessRequested = false;
            {
                std::scoped_lock lock(mIngressMutex);
                const auto* record = recordLocked();
                if (!record || !HasP618Or622AuthenticatedWorldLocked(*record)) return;
                if (wireId != 70 && (record->p618Or622ActorDirectory != Phase::Submitted ||
                                     record->p618Or622BiomeDirectory != Phase::Submitted)) return;
                if (wireId == kP622SubChunkPacketId &&
                    (!record->p618Or622RequestColumnSubmitted || !record->p618Or622SubChunkRequestForwarded)) return;
                if (wireId == 21 && !record->p618Or622LevelChunkSubmitted) return;
                witnessRequested = wireId == kP622SubChunkPacketId && record->p120Pre662Spawn.needsRequestedTerrain();
            }
            std::string target;
            P120UndimensionedChunkForm form = P120UndimensionedChunkForm::Inline;
            const auto status = projectTerrain(target, form);
            if (status != P2225ChunkConversionStatus::Converted) {
                reject("short_bootstrap_native_terrain_unverified");
                return;
            }
            const bool witness = witnessRequested && native::P120ProjectedSubChunkProvidesTerrain(target);
            if (send(packet, std::move(target)) && (wireId == kP622LevelChunkPacketId || wireId == 121 || witness)) {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = recordLocked(); record && HasP618Or622AuthenticatedWorldLocked(*record)) {
                    auto& stage = record->p120Pre662Spawn;
                    if (wireId == kP622LevelChunkPacketId) {
                        record->p618Or622LevelChunkSubmitted = true;
                        const bool requestColumn = form == P120UndimensionedChunkForm::SubChunksRequested;
                        if (requestColumn) record->p618Or622RequestColumnSubmitted = true;
                        stage.columnSubmitted(requestColumn);
                    } else if (wireId == 121) stage.publisherSubmitted();
                    else if (witness) stage.requestedTerrainSubmitted();
                }
            }
            return;
        }

        const auto phase = [&](IngressRecord& record) -> Phase& {
            return actors ? record.p618Or622ActorDirectory : record.p618Or622BiomeDirectory;
        };
        {
            std::scoped_lock lock(mIngressMutex);
            auto* record = recordLocked();
            if (!record || !record->p618Or622HashedStartGamePairSubmitted || !record->startGameForwarded ||
                record->startGameRuntimeId == 0 || phase(*record) != Phase::Pending) return;
            phase(*record) = Phase::Sending;
        }
        std::string target;
        if (actors) {
            const auto project = p618 ? ProjectP2225ActorDirectoryToP618 : ProjectP2225ActorDirectoryToP622;
            if (!project(body, target, native::Sha256Lowercase)) {
                reject("short_bootstrap_native_actor_directory_unverified");
                return;
            }
        } else {
            const auto status = p618 ? ProjectP2225ServerBiomesToP618(body, target)
                                     : ProjectP2225ServerBiomesToP622(body, target);
            const auto findBiome = p618 ? FindP618BiomeId : FindP622BiomeId;
            const auto level = ll::service::getLevel();
            if (status == P944BiomeStatus::UnsupportedGeneration) {
                reject("short_bootstrap_native_biome_generation_present");
                return;
            }
            if (status != P944BiomeStatus::Converted || !level ||
                !CheckP120VanillaBiomeRegistry(*level, findBiome)) {
                reject("short_bootstrap_native_biome_directory_unverified");
                return;
            }
        }
        if (!send(packet, std::move(target))) return;
        std::scoped_lock lock(mIngressMutex);
        if (auto* record = recordLocked(); record && record->p618Or622HashedStartGamePairSubmitted &&
            record->startGameForwarded && phase(*record) == Phase::Sending)
            phase(*record) = Phase::Submitted;
    } catch (...) {
        (void)withholdPreview();
        reject("short_bootstrap_native_send_failure");
    }
}

MagicStar::IngressRecord* MagicStar::FindP630PackRecordLocked(const LatestConnectionSelection& selected) {
    static_assert(UsesP630Bootstrap(kP630Protocol));
    if (!UsesP630Bootstrap(selected.protocol)) return nullptr;
    auto* record = FindLegacyWorldRecord(selected.connection_identity, selected);
    if (!record || record->transport != NetworkIdentifier::Type::RakNet) return nullptr;
    const auto session = mSessions.lookup(record->identity.ownerKey);
    if (!session || session->protocol != kP630Protocol ||
        session->connectionToken != record->identity.connectionToken ||
        (session->state != SessionState::LoginForwarded && session->state != SessionState::Authenticated))
        return nullptr;
    return record;
}

bool MagicStar::HasP630AuthenticatedWorldLocked(const IngressRecord& record) {
    return record.protocol == kP630Protocol && record.p630ResourcePacks.stackConfirmed() &&
           record.p630HashedStartGamePair && record.startGameForwarded && record.startGameRuntimeId != 0 &&
           record.authenticated_player && record.authenticated_player->runtime_id == record.startGameRuntimeId &&
           mSessions.isAuthenticated(record.identity.ownerKey, record.identity.connectionToken, kP630Protocol);
}

bool MagicStar::HasP120Pre662AuthenticatedWorldLocked(const IngressRecord& record) {
    if (UsesP618Or622Bootstrap(record.protocol)) return HasP618Or622AuthenticatedWorldLocked(record);
    if (UsesP630Bootstrap(record.protocol)) return HasP630AuthenticatedWorldLocked(record);
    if (UsesP649Bootstrap(record.protocol)) return HasP649AuthenticatedWorldLocked(record);
    return false;
}

bool MagicStar::HasP120InitialRespawnWorldLocked(const IngressRecord& record) {
    if (record.transport != NetworkIdentifier::Type::RakNet || record.startGameFailed ||
        record.p120ShortReadOnlyTerrain.enabled() || record.p649ReadOnlyTerrain.enabled() ||
        record.p662ReadOnlyTerrain.enabled() || record.p671ReadOnlyTerrain.enabled()) return false;
    if (record.protocol == 671) return HasP671AuthenticatedWorldLocked(record);
    if (record.protocol == 662) return HasP662AuthenticatedWorldLocked(record);
    return HasP120Pre662AuthenticatedWorldLocked(record);
}

bool MagicStar::TrySendP120InitialRespawn(NetworkIdentifier const& source, Packet const& packet, SubClientId subId,
                                        LatestConnectionSelection const& selected, native::PacketSend const& origin) {
    static_assert(static_cast<std::uint32_t>(Id::Respawn) == 45);
    if (subId != SubClientId::PrimaryClient || packet.mSenderSubId != SubClientId::PrimaryClient || isStopping())
        return true;
    try {
        BinaryStream stream;
        packet.write(stream);
        {
            std::scoped_lock lock(mIngressMutex);
            auto* record = FindLegacyWorldRecord(selected.connection_identity, selected);
            if (!record) return true;
            // Leave later world resets and read-only previews on their existing per-version routes.
            if (!record->initialLoading.awaitingRespawn() || !HasP120InitialRespawnWorldLocked(*record) ||
                !IsP120ServerRespawn(stream.mBuffer, record->startGameRuntimeId)) return false;
        }
        const P1001BodyPacket outgoing(packet, std::move(stream.mBuffer));
        (void)origin.sendCurrent(*this, source, outgoing, subId, selected);
    } catch (...) {
        rejectLatestStartGame(source, subId, selected);
    }
    return true;
}

bool MagicStar::HasP120Pre662NativeMovementLocked(const IngressRecord& record) {
    return HasP120Pre662ProvenPlayerCorrection(static_cast<std::uint32_t>(record.protocol)) &&
        record.p120Pre662Spawn.nativeInitialised() && HasP120Pre662AuthenticatedWorldLocked(record);
}

bool MagicStar::HasP120OlderNativeChatWorldLocked(const IngressRecord& record) {
    if (!HasP120OlderPlainChat(record.protocol)) return false;
    if (UsesP662Bootstrap(record.protocol)) return HasP662NativeMovementLocked(record);
    return record.p120Pre662Spawn.nativeInitialised() && HasP120Pre662AuthenticatedWorldLocked(record);
}

void MagicStar::SendP630Packet(NetworkIdentifier const& source, Packet const& packet, SubClientId subId,
                              LatestConnectionSelection const& selected, native::PacketSend const& origin) {
    const auto recordLocked = [&] { return FindP630PackRecordLocked(selected); };
    const auto current = [&] {
        if (!native::matchesSessionIdentity(source, selected.connection_identity)) return false;
        std::scoped_lock lock(mIngressMutex);
        return recordLocked() != nullptr;
    };
    if (!UsesP630Bootstrap(selected.protocol) || subId != SubClientId::PrimaryClient ||
        packet.mSenderSubId != SubClientId::PrimaryClient || isStopping() || !current()) return;
    const auto id = packet.getId();
    const auto wireId = static_cast<std::uint32_t>(id);
    static_assert(static_cast<std::uint32_t>(Id::Text) == kP120OlderChatPacketId);
    const bool plainChat = id == Id::Text;
    const auto pack = P671PackServerKind(wireId); // Only ID classification is shared.
    static_assert(static_cast<std::uint32_t>(Id::AvailableActorIDList) == kP630AvailableActorIdentifiersPacketId);
    static_assert(static_cast<std::uint32_t>(Id::BiomeDefinitionList) == kP630BiomeDefinitionListPacketId);
    static_assert(static_cast<std::uint32_t>(Id::FullChunkData) == kP630LevelChunkPacketId);
    static_assert(static_cast<std::uint32_t>(Id::SubChunkPacket) == kP630SubChunkPacketId);
    static_assert(static_cast<std::uint32_t>(Id::CreativeContent) == kP630CreativeContentPacketId);
    const bool actors = id == Id::AvailableActorIDList;
    const bool biomes = id == Id::BiomeDefinitionList;
    const bool creative = id == Id::CreativeContent;
    const bool inventory = IsP120BoundInventoryDisplayPacket(wireId);
    const bool movement = IsP120Pre662SelfMovementPacket(id);
    const bool chunkColumn = id == Id::FullChunkData;
    const bool chunkSections = id == Id::SubChunkPacket;
    const bool chunkBlock = id == Id::UpdateBlock;
    static_assert(static_cast<std::uint32_t>(Id::UpdateBlock) == 21U);
    const bool chunkControl = wireId == 70 || wireId == 121;
    static native::LegacyPacketObservation observation;
    const auto note = [&](const char* stage) { observation.note(getSelf(), kP630Protocol, wireId, stage); };
    const auto reject = [&](const char* stage) {
        note(stage);
        rejectLatestStartGame(source, subId, selected);
    };
    const auto visualOptions = native::P120ReadOnlyVisualsRequested(selected.protocol);
    const bool readOnlyPreviewRequested = visualOptions.enabled();
    const auto withholdPreview = [&](bool onlyPendingOrVisible = false) {
        return native::WithholdP120ShortLeafPreview(readOnlyPreviewRequested, mIngressMutex, recordLocked, onlyPendingOrVisible);
    };

    try {
        if (id == Id::ServerToClientHandshake) {
            // Leave the opaque native #3 on the original BDS encryption path.
            bool permitted = false;
            {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = recordLocked()) permitted = record->p630ResourcePacks.beginNativeHandshakeSend();
            }
            if (!permitted) { reject("p630_native_handshake_order"); return; }
            if (current()) origin(source, packet, subId);
            return;
        }
        if (!pack && !plainChat && !actors && !biomes && !creative && !inventory && !movement && !chunkColumn && !chunkSections && !chunkBlock &&
            !chunkControl &&
            id != Id::StartGame && id != Id::ItemRegistryPacket) {
            const bool worldReset = wireId == 45U || wireId == 61U;
            if (withholdPreview(!worldReset)) {
                reject("short_leaf_unknown_terrain_transition");
                return;
            }
            note("p630_outside_bootstrap_prefix");
            return;
        }
        BinaryStream stream;
        packet.write(stream);
        const auto body = std::string_view(stream.mBuffer);
        const auto send = [&](Packet const& description, std::string bytes) {
            if (!current()) return false;
            const P1001BodyPacket framed(description, std::move(bytes));
            origin(source, framed, subId);
            return true;
        };

        if (plainChat) {
            ForwardP120NativePlainChat(mIngressMutex, selected.protocol, body,
                [&] {
                    const auto* record = recordLocked();
                    return record && HasP120OlderNativeChatWorldLocked(*record);
                },
                [&](std::string legacy) { return send(packet, std::move(legacy)); });
            return;
        }

        if (id == Id::PlayStatus && body.size() == 4 &&
            body.substr(0, 3) == std::string_view("\0\0\0", 3)) {
            const auto status = static_cast<std::uint8_t>(body.back());
            if (IsP671NativePlayerSpawn(body)) {
                const auto decision = ForwardP120ActualNativeSpawn(mIngressMutex,
                    [&]() -> IngressRecord* {
                        auto* record = recordLocked();
                        return record && HasP630AuthenticatedWorldLocked(*record) ? record : nullptr;
                    },
                    [](const IngressRecord& record) {
                        using Directory = IngressRecord::P630DirectoryPhase;
                        return record.p630NativeRegistryObserved &&
                            record.p630ActorDirectory == Directory::Submitted &&
                            record.p630BiomeDirectory == Directory::Submitted &&
                            record.p630CreativeCatalogue == Directory::Submitted;
                    },
                    [&] { return send(packet, std::string(body)); });
                if (decision == P120SpawnReservation::PrefixIncomplete) reject("p630_native_spawn_prerequisites");
                return;
            }
            if (status == 1 || status == 2 || (status >= 4 && status <= 9)) {
                (void)send(packet, std::string(body));
                return;
            }
        }

        if (pack) {
            std::string target;
            bool allowed = false;
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = recordLocked();
                if (!record) return;
                allowed = record->p630ResourcePacks.prepareNativeSend(*pack, body, target);
            }
            if (!allowed) { reject("p630_pack_profile_or_order"); return; }
            if (!send(packet, std::move(target))) reject("p630_pack_send");
            return;
        }
        if (id == Id::ItemRegistryPacket) {
            // The same ID is an incompatible modern packet. Consume it.
            if (native::Sha256Lowercase(body) != detail::kP944NativeItemRegistrySha256) {
                reject("p630_native_registry_unverified");
                return;
            }
            std::scoped_lock lock(mIngressMutex);
            if (auto* record = recordLocked(); record && record->p630ResourcePacks.stackConfirmed())
                record->p630NativeRegistryObserved = true;
            return;
        }
        if (id == Id::StartGame) {
            const auto& start = static_cast<const StartGamePacket&>(packet);
            if (static_cast<bool>(start.mServerEnabledClientSideGeneration) ||
                !static_cast<bool>(start.mBlockNetworkIdsAreHashes)) {
                reject("p630_native_world_generation_or_block_mode_unverified");
                return;
            }
            const P2168StartGameIdentity owner{start.mRuntimeId.get().rawID, start.mEntityId.get().rawID};
            bool packComplete = false;
            {
                std::scoped_lock lock(mIngressMutex);
                const auto* record = recordLocked();
                if (!record) return;
                if (record->startGameForwarded && record->startGameRuntimeId == owner.runtime_id &&
                    record->startGamePlayerUniqueId == owner.unique_id) return;
                packComplete = record->p630ResourcePacks.stackConfirmed();
            }
            if (!packComplete) { reject("p630_start_game_order"); return; }
            const auto level = ll::service::getLevel();
            const auto items = level ? SerializeNativeItemRegistry(*level) : std::nullopt;
            const auto component = MinecraftPackets::createPacket(Id::ItemRegistryPacket);
            static_assert(static_cast<std::uint32_t>(Id::ItemRegistryPacket) == kP630ItemComponentPacketId);
            P630InitialWorldBodies projected;
            if (!items || !component || component->getId() != Id::ItemRegistryPacket ||
                PrepareP630InitialWorld(body, projected, native::Sha256Lowercase) != StartGameConversionStatus::Converted) {
                reject("p630_start_game_profile");
                return;
            }
            detail::StartGameCursor prefix(projected.startGame.body);
            const auto unique = prefix.signed64();
            const auto runtime = prefix.var64();
            const auto* catalogue = BindP630VanillaCatalogue(*items, projected.startGame.embeddedItems,
                                                             native::Sha256Lowercase);
            if (!prefix.valid() || unique != owner.unique_id || runtime != owner.runtime_id ||
                projected.startGame.nativeRuntimeId != owner.runtime_id ||
                !projected.startGame.publishedBlockIdsAreHashes || !catalogue) {
                reject("p630_start_game_identity_or_block_mode");
                return;
            }
            P2168StartGameReservation attempt{owner};
            const auto reserved = ReserveP2168StartGame(source, selected, attempt);
            if (reserved == P2168StartGameSend::Coalesced) return;
            if (reserved != P2168StartGameSend::Reserved) { reject("p630_start_game_pair_send"); return; }
            const auto delivery = InvokeStartGame(
                [&] { return send(packet, std::move(projected.startGame.body)); },
                [&] { return send(*component, std::move(projected.itemComponents)) && current(); });
            const bool previewOverworld = readOnlyPreviewRequested &&
                static_cast<int>(start.mSettings.get().mSpawnSettings.get().dimension.get()) == 0;
            CompleteP2168StartGame(source, selected, attempt, delivery,
                P630ServerGeneratedHashPublication{catalogue, previewOverworld});
            return;
        }

        using Phase = IngressRecord::P630DirectoryPhase;
        if (actors || biomes) {
            const auto phase = [&](IngressRecord& record) -> Phase& {
                return actors ? record.p630ActorDirectory : record.p630BiomeDirectory;
            };
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = recordLocked();
                if (!record || !record->p630HashedStartGamePair || !record->startGameForwarded ||
                    record->startGameRuntimeId == 0 || phase(*record) != Phase::Pending) return;
                phase(*record) = Phase::Sending;
            }
            std::string target;
            if (actors) {
                if (!ProjectP2225ActorDirectoryToP630(body, target, native::Sha256Lowercase)) {
                    reject("p630_native_actor_directory_unverified");
                    return;
                }
            } else {
                const auto status = ProjectP2225ServerBiomesToP630(body, target);
                const auto level = ll::service::getLevel();
                if (status == P944BiomeStatus::UnsupportedGeneration) {
                    reject("p630_native_biome_generation_present");
                    return;
                }
                if (status != P944BiomeStatus::Converted || !level ||
                    !CheckP120VanillaBiomeRegistry(*level, FindP630BiomeId)) {
                    reject("p630_native_biome_directory_unverified");
                    return;
                }
            }
            if (!send(packet, std::move(target))) return;
            std::scoped_lock lock(mIngressMutex);
            if (auto* record = recordLocked(); record && record->p630HashedStartGamePair &&
                record->startGameForwarded && phase(*record) == Phase::Sending)
                phase(*record) = Phase::Submitted;
            return;
        }

        if (movement) {
            const auto result = ForwardP120Pre662SelfMovement(mIngressMutex,
                static_cast<std::uint32_t>(selected.protocol), id, body,
                [&]() -> std::uint64_t {
                    const auto* record = recordLocked();
                    return record && HasP120Pre662NativeMovementLocked(*record) ? record->startGameRuntimeId : 0;
                },
                [&](std::string projected) { return send(packet, std::move(projected)); });
            if (result == P120SelfMovementDelivery::Unrepresentable)
                reject("p630_native_self_movement_unrepresentable");
            return;
        }

        if (inventory) {
            using View = P120InventoryDisplaySelection<P630CatalogueBinding, P630TerrainNetworkIds>;
            const auto lookup = [&]() -> View {
                auto* record = recordLocked();
                if (!record || !HasP630AuthenticatedWorldLocked(*record) ||
                    !record->p630NativeRegistryObserved || !record->p630Catalogue) return {};
                return {record->p630Catalogue, &record->p630MainInventory,
                         record->startGameRuntimeId, P630TerrainNetworkIds::StateHashes};
            };
            const auto result = DeliverP120BoundInventoryDisplay(mIngressMutex, wireId, body, lookup,
                ConvertP2225InventoryContentToP630, ConvertP2225InventorySlotToP630, ConvertP2225EquipmentToP630,
                [&](std::string bytes) { return send(packet, std::move(bytes)); });
            if (result == P120InventoryDisplayDelivery::Unrepresentable) note("p630_native_inventory_display_omitted");
            return; // Never authorize a client write.
        }

        if (creative) {
            const P630CatalogueBinding* catalogue = nullptr;
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = recordLocked();
                if (!record || !HasP630AuthenticatedWorldLocked(*record) ||
                    !record->p630NativeRegistryObserved || !record->p630Catalogue ||
                    record->p630CreativeCatalogue != Phase::Pending) return;
                catalogue = record->p630Catalogue;
                record->p630CreativeCatalogue = Phase::Sending;
            }
            std::string target;
            const auto status = ConvertP2225CreativeContentToP630(
                body, target, catalogue, P630TerrainNetworkIds::StateHashes);
            const bool submitted = status == P2225InventoryConversionStatus::Converted && send(packet, std::move(target));
            {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = recordLocked(); record && HasP630AuthenticatedWorldLocked(*record) &&
                    record->p630Catalogue == catalogue && record->p630CreativeCatalogue == Phase::Sending)
                    record->p630CreativeCatalogue = submitted ? Phase::Submitted : Phase::Pending;
            }
            if (status != P2225InventoryConversionStatus::Converted) note("p630_native_creative_omitted");
            return;
        }

        if (readOnlyPreviewRequested && native::ForwardP120ShortLeafPreview(mIngressMutex, recordLocked,
                [&](const IngressRecord& r) { return HasP630AuthenticatedWorldLocked(r); },
                [](const IngressRecord& r) -> const void* { return r.p630Catalogue; },
                [](const IngressRecord& r) {
                    return r.p630ActorDirectory == Phase::Submitted && r.p630BiomeDirectory == Phase::Submitted;
                },
                &IngressRecord::p630LevelChunkSubmitted, &IngressRecord::p630RequestColumnSubmitted,
                &IngressRecord::p630SubChunkRequestForwarded, selected.protocol, wireId, body,
                P120ShortPreviewPalette::StateHashes,
                [&](std::string& target, P120UndimensionedChunkForm& form) {
                    using Status = P2225ChunkConversionStatus;
                    if (chunkColumn || chunkSections || chunkBlock)
                        return ProjectP2225P630ServerGroundTerrain(wireId, body, target, P630TerrainNetworkIds::StateHashes, &form);
                    return ProjectP2225P630ChunkControl(wireId, body, target) ? Status::Converted : Status::Unsupported;
                },
                [&](std::string target) { return send(packet, std::move(target)); },
                [&] { reject("p630_read_only_terrain_withheld"); }, visualOptions)) return;

        bool witnessRequested = false;
        {
            std::scoped_lock lock(mIngressMutex);
            const auto* record = recordLocked();
            if (!record || !HasP630AuthenticatedWorldLocked(*record)) return;
            if (wireId != 70 && (record->p630ActorDirectory != Phase::Submitted ||
                                 record->p630BiomeDirectory != Phase::Submitted)) return;
            if (chunkSections && (!record->p630RequestColumnSubmitted || !record->p630SubChunkRequestForwarded))
                return;
            if (chunkBlock && !record->p630LevelChunkSubmitted) return;
            witnessRequested = chunkSections && record->p120Pre662Spawn.needsRequestedTerrain();
        }
        std::string target;
        P630LevelChunkForm form = P630LevelChunkForm::Inline;
        if (chunkColumn || chunkSections || chunkBlock) {
            if (ProjectP2225P630ServerGroundTerrain(wireId, body, target, P630TerrainNetworkIds::StateHashes, &form) !=
                P2225ChunkConversionStatus::Converted) {
                // UpdateBlock did not participate in the older boot prefix.
                // Omit an unverified optional update without closing it.
                if (chunkBlock) note("p630_block_update_omitted");
                else reject(chunkColumn ? "p630_chunk_column_unverified" : "p630_subchunk_unverified");
                return;
            }
        } else if (!ProjectP2225P630ChunkControl(wireId, body, target)) {
            reject("p630_chunk_control_unverified");
            return;
        }
        const bool witness = witnessRequested && native::P120ProjectedSubChunkProvidesTerrain(target);
        if (send(packet, std::move(target)) && (chunkColumn || wireId == 121 || witness)) {
            std::scoped_lock lock(mIngressMutex);
            if (auto* record = recordLocked(); record && HasP630AuthenticatedWorldLocked(*record)) {
                auto& stage = record->p120Pre662Spawn;
                if (chunkColumn) {
                    record->p630LevelChunkSubmitted = true;
                    const bool requestColumn = form == P630LevelChunkForm::SubChunksRequested;
                    if (requestColumn) record->p630RequestColumnSubmitted = true;
                    stage.columnSubmitted(requestColumn);
                } else if (wireId == 121) stage.publisherSubmitted();
                else if (witness) stage.requestedTerrainSubmitted();
            }
        }
    } catch (...) {
        (void)withholdPreview();
        reject("p630_native_send_failure");
    }
}

MagicStar::IngressRecord* MagicStar::FindP649PackRecordLocked(const LatestConnectionSelection& selected) {
    static_assert(UsesP649Bootstrap(kP649Protocol));
    if (!UsesP649Bootstrap(selected.protocol)) return nullptr;
    auto* record = FindLegacyWorldRecord(selected.connection_identity, selected);
    if (!record || record->transport != NetworkIdentifier::Type::RakNet) return nullptr;
    const auto session = mSessions.lookup(record->identity.ownerKey);
    if (!session || session->protocol != kP649Protocol ||
        session->connectionToken != record->identity.connectionToken ||
        (session->state != SessionState::LoginForwarded && session->state != SessionState::Authenticated))
        return nullptr;
    return record;
}

bool MagicStar::HasP649AuthenticatedWorldLocked(const IngressRecord& record) {
    return record.protocol == kP649Protocol && record.p649ResourcePacks.stackConfirmed() &&
           record.startGameForwarded && record.startGameRuntimeId != 0 &&
           record.p649TerrainMode == P649TerrainNetworkIds::PaletteOrdinals &&
           record.authenticated_player && record.authenticated_player->runtime_id == record.startGameRuntimeId &&
           mSessions.isAuthenticated(record.identity.ownerKey, record.identity.connectionToken, kP649Protocol);
}

void MagicStar::SendP649Packet(NetworkIdentifier const& source, Packet const& packet, SubClientId subId,
                              LatestConnectionSelection const& selected, native::PacketSend const& origin) {
    const auto recordLocked = [&] { return FindP649PackRecordLocked(selected); };
    const auto current = [&] {
        if (!native::matchesSessionIdentity(source, selected.connection_identity)) return false;
        std::scoped_lock lock(mIngressMutex);
        return recordLocked() != nullptr;
    };
    if (!UsesP649Bootstrap(selected.protocol) || subId != SubClientId::PrimaryClient ||
        packet.mSenderSubId != SubClientId::PrimaryClient || isStopping() || !current()) return;
    const auto id = packet.getId();
    const auto wireId = static_cast<std::uint32_t>(id);
    static_assert(static_cast<std::uint32_t>(Id::Text) == kP120OlderChatPacketId);
    const bool plainChat = id == Id::Text;
    const auto pack = P671PackServerKind(wireId); // Same IDs only; the wire state is 649-specific.
    static_assert(static_cast<std::uint32_t>(Id::AvailableActorIDList) == kP649AvailableActorIdentifiersPacketId);
    static_assert(static_cast<std::uint32_t>(Id::BiomeDefinitionList) == kP649BiomeDefinitionListPacketId);
    static_assert(static_cast<std::uint32_t>(Id::CreativeContent) == kP649CreativeContentPacketId);
    const bool actors = id == Id::AvailableActorIDList;
    const bool biomes = id == Id::BiomeDefinitionList;
    const bool creative = id == Id::CreativeContent;
    const bool inventory = IsP120BoundInventoryDisplayPacket(wireId);
    const bool terrain = IsP649TerrainBootstrapPacket(wireId);
    static native::LegacyPacketObservation observation;
    const auto note = [&](const char* stage) { observation.note(getSelf(), kP649Protocol, wireId, stage); };
    const auto reject = [&](const char* stage) {
        note(stage);
        rejectLatestStartGame(source, subId, selected);
    };
    const auto visualOptions = native::P120ReadOnlyVisualsRequested(selected.protocol);
    const bool readOnlyPreviewRequested = visualOptions.enabled();
    const auto withholdLeafPreview = [&](bool onlyPendingOrVisible = false) noexcept {
        if (!readOnlyPreviewRequested) return false;
        try {
            std::scoped_lock lock(mIngressMutex);
            if (auto* record = recordLocked(); record && record->p649ReadOnlyTerrain.enabled()) {
                auto& preview = record->p649ReadOnlyTerrain;
                if (!onlyPendingOrVisible || preview.hasPendingOrPossibleAir()) {
                    preview.withhold();
                    return true;
                }
            }
        } catch (...) {}
        return false;
    };

    try {
        if (id == Id::ServerToClientHandshake) {
            // The original BDS send owns encryption. Do not serialize, inspect
            // or replace its handshake body or update any authentication state.
            bool permitted = false;
            {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = recordLocked()) permitted = record->p649ResourcePacks.beginNativeHandshakeSend();
            }
            if (!permitted) { reject("p649_native_handshake_order"); return; }
            if (current()) origin(source, packet, subId);
            return;
        }
        if (!pack && !plainChat && !actors && !biomes && !creative && !inventory && !terrain && id != Id::StartGame && id != Id::ItemRegistryPacket) {
            const bool worldReset = wireId == 45U || wireId == 61U;
            if (withholdLeafPreview(!worldReset)) {
                reject("p649_read_only_unsupported_transition");
                return;
            }
            note("p649_outside_bootstrap_prefix");
            return;
        }

        BinaryStream stream;
        packet.write(stream);
        const auto body = std::string_view(stream.mBuffer);
        const auto send = [&](Packet const& description, std::string bytes) {
            if (!current()) return false;
            const P1001BodyPacket framed(description, std::move(bytes));
            origin(source, framed, subId);
            return true;
        };

        if (plainChat) {
            ForwardP120NativePlainChat(mIngressMutex, selected.protocol, body,
                [&] {
                    const auto* record = recordLocked();
                    return record && HasP120OlderNativeChatWorldLocked(*record);
                },
                [&](std::string legacy) { return send(packet, std::move(legacy)); });
            return;
        }

        if (id == Id::PlayStatus && body.size() == 4 &&
            body.substr(0, 3) == std::string_view("\0\0\0", 3)) {
            const auto status = static_cast<std::uint8_t>(body.back());
            if (IsP671NativePlayerSpawn(body)) {
                const auto decision = ForwardP120ActualNativeSpawn(mIngressMutex,
                    [&]() -> IngressRecord* {
                        auto* record = recordLocked();
                        return record && HasP649AuthenticatedWorldLocked(*record) ? record : nullptr;
                    },
                    [](const IngressRecord& record) {
                        using Directory = IngressRecord::P649DirectoryPhase;
                        return record.p649NativeRegistryObserved &&
                            record.p649ActorDirectory == Directory::Submitted &&
                            record.p649BiomeDirectory == Directory::Submitted &&
                            record.p649CreativeCatalogue == Directory::Submitted;
                    },
                    [&] { return send(packet, std::string(body)); });
                if (decision == P120SpawnReservation::PrefixIncomplete) reject("p649_native_spawn_prerequisites");
                return;
            }
            if (status == 1 || status == 2 || (status >= 4 && status <= 9)) {
                (void)send(packet, std::string(body)); // Known exact failure values; never advance the phase.
                return;
            }
        }

        if (pack) {
            std::string legacy;
            bool allowed = false;
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = recordLocked();
                if (!record) return;
                allowed = record->p649ResourcePacks.prepareNativeSend(*pack, body, legacy);
            }
            if (!allowed) { reject("p649_pack_profile_or_order"); return; }
            if (!send(packet, std::move(legacy))) reject("p649_pack_send");
            return;
        }

        if (actors || biomes) {
            using Phase = IngressRecord::P649DirectoryPhase;
            const auto phase = [&](IngressRecord& record) -> Phase& {
                return actors ? record.p649ActorDirectory : record.p649BiomeDirectory;
            };
            const auto hasWorldPair = [](const IngressRecord& record) {
                return record.p649ResourcePacks.stackConfirmed() && record.startGameForwarded &&
                       record.startGameRuntimeId != 0 && record.p649TerrainMode.has_value();
            };
            bool pairSubmitted = false;
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = recordLocked();
                if (!record) return;
                pairSubmitted = hasWorldPair(*record);
                if (pairSubmitted) {
                    if (phase(*record) != Phase::Pending) return;
                    phase(*record) = Phase::Sending;
                }
            }
            if (!pairSubmitted) {
                // Do not cache or synthesize a missing authoritative packet.
                note("p649_directory_before_start_game_pair");
                return;
            }

            std::string target;
            if (actors) {
                if (!ProjectP2225ActorDirectoryToP649(body, target, native::Sha256Lowercase)) {
                    reject("p649_native_actor_directory_unverified");
                    return;
                }
            } else {
                const auto status = ProjectP2225ServerBiomesToP649(body, target);
                if (status == P944BiomeStatus::UnsupportedGeneration) {
                    reject("p649_native_biome_generation_present");
                    return;
                }
                const auto level = ll::service::getLevel();
                if (status != P944BiomeStatus::Converted || !level ||
                    !CheckP120VanillaBiomeRegistry(*level, FindP649BiomeId)) {
                    reject("p649_native_biome_directory_unverified");
                    return;
                }
            }
            if (!send(packet, std::move(target))) return;
            std::scoped_lock lock(mIngressMutex);
            if (auto* record = recordLocked(); record && hasWorldPair(*record) && phase(*record) == Phase::Sending) {
                phase(*record) = Phase::Submitted;
            }
            return;
        }

        if (inventory) {
            using View = P120InventoryDisplaySelection<P649CatalogueBinding, P649TerrainNetworkIds>;
            const auto lookup = [&]() -> View {
                auto* record = recordLocked();
                if (!record || !HasP649AuthenticatedWorldLocked(*record) ||
                    record->p649TerrainMode != P649TerrainNetworkIds::PaletteOrdinals ||
                    !record->p649NativeRegistryObserved || !record->p649Catalogue) return {};
                return {record->p649Catalogue, &record->p649MainInventory,
                         record->startGameRuntimeId, *record->p649TerrainMode};
            };
            const auto result = DeliverP120BoundInventoryDisplay(mIngressMutex, wireId, body, lookup,
                ConvertP2225InventoryContentToP649, ConvertP2225InventorySlotToP649, ConvertP2225EquipmentToP649,
                [&](std::string bytes) { return send(packet, std::move(bytes)); });
            if (result == P120InventoryDisplayDelivery::Unrepresentable) note("p649_native_inventory_display_omitted");
            return; // Never authorize a client write.
        }

        if (creative) {
            using Phase = IngressRecord::P649DirectoryPhase;
            const P649CatalogueBinding* catalogue = nullptr;
            std::optional<P649TerrainNetworkIds> mode;
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = recordLocked();
                if (!record || !HasP649AuthenticatedWorldLocked(*record) ||
                    !record->p649NativeRegistryObserved || !record->p649Catalogue ||
                    !record->p649TerrainMode || record->p649CreativeCatalogue != Phase::Pending) return;
                catalogue = record->p649Catalogue;
                mode = record->p649TerrainMode;
                record->p649CreativeCatalogue = Phase::Sending;
            }
            std::string target;
            const auto status = ConvertP2225CreativeContentToP649(body, target, catalogue, *mode);
            const bool submitted = status == P2225InventoryConversionStatus::Converted && send(packet, std::move(target));
            {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = recordLocked(); record && HasP649AuthenticatedWorldLocked(*record) &&
                    record->p649TerrainMode == mode && record->p649Catalogue == catalogue &&
                    record->p649CreativeCatalogue == Phase::Sending)
                    record->p649CreativeCatalogue = submitted ? Phase::Submitted : Phase::Pending;
            }
            if (status != P2225InventoryConversionStatus::Converted) note("p649_native_creative_omitted");
            return;
        }

        if (terrain) {
            std::optional<P649TerrainNetworkIds> mode;
            bool witnessRequested = false;
            bool readOnly = false;
            bool reserved = false;
            bool needsFullSnapshot = false;
            std::optional<P2168StartGameIdentity> previewOwner;
            const P649CatalogueBinding* previewCatalogue = nullptr;
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = recordLocked();
                if (!record || !HasP649AuthenticatedWorldLocked(*record)) return;
                using Phase = IngressRecord::P649DirectoryPhase;
                auto& preview = record->p649ReadOnlyTerrain;
                readOnly = readOnlyPreviewRequested && preview.enabled();
                const bool directoryReady = wireId == 70 || (record->p649ActorDirectory == Phase::Submitted &&
                    record->p649BiomeDirectory == Phase::Submitted);
                const bool columnReady = (wireId != 21 && wireId != kP649SubChunkPacketId) ||
                    record->p649LevelChunkSubmitted;
                if (!directoryReady || !columnReady) {
                    // Keep 649's preexisting early-drop behavior unless an
                    // unresolved mutation could affect the read-only view.
                    if (!readOnly || !preview.hasPendingOrPossibleAir()) return;
                } else if (readOnly && record->startGamePlayerUniqueId && record->p649Catalogue) {
                    needsFullSnapshot = preview.needsFullSnapshot();
                    reserved = preview.beginTerrain(wireId, true, visualOptions.withholdUnprovenSubChunkRefresh());
                    previewOwner = P2168StartGameIdentity{record->startGameRuntimeId, *record->startGamePlayerUniqueId};
                    previewCatalogue = record->p649Catalogue;
                }
                mode = record->p649TerrainMode;
                witnessRequested = wireId == kP649SubChunkPacketId && record->p120Pre662Spawn.needsRequestedTerrain();
            }
            const auto terrainFailed = [&] {
                if (readOnly) (void)withholdLeafPreview();
                reject("p649_ordinal_terrain_unverified");
            };
            if (!mode) return;
            if (readOnly && !reserved) { terrainFailed(); return; }
            const auto terrainRecordLocked = [&]() -> IngressRecord* {
                auto* record = recordLocked();
                if (!record || !HasP649AuthenticatedWorldLocked(*record) || record->p649TerrainMode != mode)
                    return nullptr;
                return !readOnly || (previewOwner && record->startGameRuntimeId == previewOwner->runtime_id &&
                    record->startGamePlayerUniqueId == previewOwner->unique_id &&
                    record->p649Catalogue == previewCatalogue) ? record : nullptr;
            };
            using Status = P2225ChunkConversionStatus;
            const bool snapshot = wireId == kP649LevelChunkPacketId || wireId == kP649SubChunkPacketId;
            std::string target;
            const auto previewSnapshot = [&]() -> P120ReadOnlyVisualProjection {
                if (*mode != P649TerrainNetworkIds::PaletteOrdinals ||
                    (wireId == kP649SubChunkPacketId && visualOptions.extended() && !witnessRequested))
                    return {};
                auto packetOptions = visualOptions;
                const bool firstRequested = witnessRequested && wireId == kP649SubChunkPacketId;
                packetOptions.reviewedDryZombieSpawnerTail &= firstRequested;
                packetOptions.reviewedWetPlants &= firstRequested;
                packetOptions.retainPrimaryType2WithExplicitRender &= firstRequested;
                packetOptions.reviewedCrossSectionWetPlants &= firstRequested;
                packetOptions.retainWetPrimaryType2WithExplicitRender &= firstRequested;
                packetOptions.reviewedWetSouthAnvil &= firstRequested;
                packetOptions.reviewedDryBushAir &= firstRequested;
                packetOptions.reviewedWetSmallFernVisual &= firstRequested;
                packetOptions.reviewedWetLichenMask1 &= firstRequested;
                packetOptions.reviewedMixedDryLeafAir &= firstRequested;
                packetOptions.reviewedWetLichenFernBush &= firstRequested;
                packetOptions.reviewedUnusedDryFire &= firstRequested;
                return ProjectP2225P120ReviewedOlderVisualSnapshot(kP649Protocol, wireId, body, target,
                    P120ShortPreviewPalette::PaletteOrdinals, packetOptions);
            };
            const bool compoundReply = readOnly && witnessRequested && visualOptions.compoundEnabled() &&
                wireId == kP649SubChunkPacketId;
            P120ReadOnlyVisualProjection result;
            if (needsFullSnapshot || compoundReply) {
                result = previewSnapshot();
            } else {
                result.status = IsP120OrdinaryGroundTerrainPacket(wireId)
                    ? ProjectP2225P649ServerGroundTerrain(wireId, body, target, *mode)
                    : ProjectP2225TerrainBootstrapToP649(wireId, body, target, *mode);
                if (readOnly && snapshot && result.status == Status::Unsupported)
                    result = previewSnapshot();
            }
            if (result.status != Status::Converted) { terrainFailed(); return; }
            const auto requestColumn = wireId == kP649LevelChunkPacketId
                ? native::P120ProjectedDimensionedColumnRequiresSubChunks(target) : std::nullopt;
            const bool witness = witnessRequested && native::P120ProjectedSubChunkProvidesTerrain(target);
            if (readOnly) {
                std::scoped_lock lock(mIngressMutex);
                auto* record = terrainRecordLocked();
                if (!record || !record->p649ReadOnlyTerrain.beforeSubmit(
                        result.replacedVisualSlot || result.usedProtectedExactTerrain)) return;
            }
            if (!send(packet, std::move(target))) {
                if (readOnly) terrainFailed();
                return;
            }
            if (readOnly || wireId == kP649LevelChunkPacketId || wireId == 121 || witness) {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = terrainRecordLocked();
                    record && (!readOnly || record->p649ReadOnlyTerrain.completeSubmission())) {
                    auto& stage = record->p120Pre662Spawn;
                    if (wireId == kP649LevelChunkPacketId) {
                        record->p649LevelChunkSubmitted = true;
                        if (requestColumn) stage.columnSubmitted(*requestColumn);
                    } else if (wireId == 121) stage.publisherSubmitted();
                    else if (witness) stage.requestedTerrainSubmitted();
                }
            }
            return;
        }

        if (id == Id::ItemRegistryPacket) {
            // The modern catalogue is not the old ItemComponent packet even
            // though the ID agrees. Check and consume it, never forward it.
            if (native::Sha256Lowercase(body) != detail::kP944NativeItemRegistrySha256) {
                reject("p649_native_registry_unverified");
                return;
            }
            std::scoped_lock lock(mIngressMutex);
            if (auto* record = recordLocked(); record && record->p649ResourcePacks.stackConfirmed())
                record->p649NativeRegistryObserved = true;
            return;
        }

        const auto& start = static_cast<const StartGamePacket&>(packet);
        if (static_cast<bool>(start.mServerEnabledClientSideGeneration)) {
            reject("p649_native_client_generation_enabled");
            return;
        }
        if (!static_cast<bool>(start.mBlockNetworkIdsAreHashes)) {
            reject("p649_native_source_not_hashed");
            return;
        }
        const P2168StartGameIdentity owner{start.mRuntimeId.get().rawID, start.mEntityId.get().rawID};
        bool packComplete = false;
        {
            std::scoped_lock lock(mIngressMutex);
            const auto* record = recordLocked();
            if (!record) return;
            if (record->startGameForwarded && record->startGameRuntimeId == owner.runtime_id &&
                record->startGamePlayerUniqueId == owner.unique_id) return;
            packComplete = record->p649ResourcePacks.stackConfirmed();
        }
        if (!packComplete) { reject("p649_start_game_order"); return; }

        // Bind this server's exact native source registry to the 649
        // item table actually in the legacy #11, not 662/671 identities.
        const auto level = ll::service::getLevel();
        const auto items = level ? SerializeNativeItemRegistry(*level) : std::nullopt;
        if (!items) {
            reject("p649_native_registry_unverified");
            return;
        }
        static_assert(static_cast<std::uint32_t>(Id::ItemRegistryPacket) == kP649ItemComponentPacketId);
        const auto component = MinecraftPackets::createPacket(Id::ItemRegistryPacket);
        P649InitialWorldBodies projected;
        if (!component || component->getId() != Id::ItemRegistryPacket ||
            PrepareP649InitialWorld(body, projected, native::Sha256Lowercase,
                P649TerrainNetworkIds::PaletteOrdinals) != StartGameConversionStatus::Converted) {
            reject("p649_start_game_profile");
            return;
        }
        detail::StartGameCursor prefix(projected.startGame.body);
        const auto unique = prefix.signed64();
        const auto runtime = prefix.var64();
        const auto* catalogue = BindP649VanillaCatalogue(*items, projected.startGame.embeddedItems,
                                                         native::Sha256Lowercase);
        if (!prefix.valid() || unique != owner.unique_id || runtime != owner.runtime_id ||
            projected.startGame.nativeRuntimeId != owner.runtime_id || !catalogue) {
            reject("p649_start_game_identity_or_catalogue");
            return;
        }
        P2168StartGameReservation attempt{owner};
        const auto reserved = ReserveP2168StartGame(source, selected, attempt);
        if (reserved == P2168StartGameSend::Coalesced) return;
        if (reserved != P2168StartGameSend::Reserved) { reject("p649_start_game_pair_send"); return; }
        const auto delivery = InvokeStartGame(
            [&] { return send(packet, std::move(projected.startGame.body)); },
            [&] { return send(*component, std::move(projected.itemComponents)) && current(); });
        const bool previewOverworld = readOnlyPreviewRequested &&
            static_cast<int>(start.mSettings.get().mSpawnSettings.get().dimension.get()) == 0;
        CompleteP2168StartGame(source, selected, attempt, delivery,
            P649StartGamePublication{projected.publishedTerrainMode, catalogue, previewOverworld});
    } catch (...) {
        (void)withholdLeafPreview();
        reject("p649_native_send_failure");
    }
}

MagicStar::IngressRecord* MagicStar::FindP662PackRecordLocked(const LatestConnectionSelection& selected) {
    static_assert(UsesP662Bootstrap(kP662Protocol));
    if (!UsesP662Bootstrap(selected.protocol)) return nullptr;
    auto* record = FindLegacyWorldRecord(selected.connection_identity, selected);
    if (!record || record->transport != NetworkIdentifier::Type::RakNet) return nullptr;
    const auto session = mSessions.lookup(record->identity.ownerKey);
    if (!session || session->protocol != kP662Protocol ||
        session->connectionToken != record->identity.connectionToken ||
        (session->state != SessionState::LoginForwarded && session->state != SessionState::Authenticated)) {
        return nullptr;
    }
    return record;
}

bool MagicStar::HasP662AuthenticatedWorldLocked(const IngressRecord& r) {
    return r.protocol == kP662Protocol && r.p662ResourcePacks.stackConfirmed() &&
           r.startGameForwarded && r.startGameRuntimeId != 0 && r.p662Catalogue &&
           r.authenticated_player && r.authenticated_player->runtime_id == r.startGameRuntimeId &&
           mSessions.isAuthenticated(r.identity.ownerKey, r.identity.connectionToken, kP662Protocol);
}

bool MagicStar::HasP662NativeMovementLocked(const IngressRecord& record) {
    return record.p662Bootstrap.canForwardMovement() && HasP662AuthenticatedWorldLocked(record);
}

void MagicStar::SendP662Packet(NetworkIdentifier const& source, Packet const& packet, SubClientId subId,
                              LatestConnectionSelection const& selected, native::PacketSend const& origin) {
    // Dedicated experimental route. Neither packet classification nor a
    // diagnostic can make a connection current or make a protocol admissible.
    const auto recordLocked = [&] { return FindP662PackRecordLocked(selected); };
    const auto current = [&] {
        if (!native::matchesSessionIdentity(source, selected.connection_identity)) return false;
        std::scoped_lock lock(mIngressMutex);
        return recordLocked() != nullptr;
    };
    if (!UsesP662Bootstrap(selected.protocol) || subId != SubClientId::PrimaryClient ||
        packet.mSenderSubId != SubClientId::PrimaryClient || isStopping() || !current()) return;
    const auto id = packet.getId();
    if (id == Id::SetTitle) {
        ForwardP120NativePlainTitle(mIngressMutex, kP662Protocol, packet, recordLocked,
            [&](const IngressRecord& record) { return HasP662NativeMovementLocked(record); },
            [&](const Packet& framed) { origin(source, framed, subId); });
        return;
    }
    const auto wireId = static_cast<std::uint32_t>(id);
    static_assert(static_cast<std::uint32_t>(Id::Text) == kP120OlderChatPacketId);
    const bool plainChat = id == Id::Text;
    const auto kind = P662BootstrapSendKind(wireId);
    const auto pack = P671PackServerKind(wireId); // Exact packet IDs, separate 662 exchange.
    static native::LegacyPacketObservation observation;
    const auto note = [&](const char* stage) { observation.note(getSelf(), kP662Protocol, wireId, stage); };
    const auto reject = [&](const char* stage) {
        note(stage);
        rejectLatestStartGame(source, subId, selected);
    };
    const auto visualOptions = native::P120ReadOnlyVisualsRequested(selected.protocol);
    const bool readOnlyPreviewRequested = visualOptions.enabled();
    const auto withholdLeafPreview = [&](bool onlyPendingOrVisible = false) noexcept {
        if (!readOnlyPreviewRequested) return false;
        try {
            std::scoped_lock lock(mIngressMutex);
            if (auto* record = recordLocked(); record && record->p662ReadOnlyTerrain.enabled()) {
                auto& preview = record->p662ReadOnlyTerrain;
                if (!onlyPendingOrVisible || preview.hasPendingOrPossibleAir()) {
                    preview.withhold();
                    return true;
                }
            }
        } catch (...) {} // Preserve the original native rejection path.
        return false;
    };

    try {
        if (id == Id::ServerToClientHandshake) {
            // Never serialize or inspect the opaque handshake. Its original
            // send/encryption and the real BDS verifier remain in charge.
            bool permitted = false;
            {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = recordLocked()) permitted = record->p662ResourcePacks.beginNativeHandshakeSend();
            }
            if (!permitted) { reject("p662_native_handshake_order"); return; }
            if (current()) origin(source, packet, subId);
            return;
        }
        if (!pack && !plainChat && kind == P662BootstrapSend::Omit) {
            // Unlike 671, ordinary 662 omits unclassified packets rather than
            // closing. In this experiment a dimension/respawn transition
            // always closes; after a possible substitution no unknown native
            // update may be silently omitted while the player keeps moving.
            const bool worldReset = wireId == 45U || wireId == 61U;
            if (withholdLeafPreview(!worldReset)) {
                reject("p662_read_only_unsupported_transition");
                return;
            }
            note("p662_unmapped_egress");
            return;
        }

        BinaryStream stream;
        packet.write(stream);
        const auto body = std::string_view(stream.mBuffer);
        const auto send = [&](Packet const& description, std::string bytes) {
            if (!current()) return false;
            const P1001BodyPacket framed(description, std::move(bytes));
            origin(source, framed, subId);
            return true;
        };

        if (plainChat) {
            ForwardP120NativePlainChat(mIngressMutex, selected.protocol, body,
                [&] {
                    const auto* record = recordLocked();
                    return record && HasP120OlderNativeChatWorldLocked(*record);
                },
                [&](std::string legacy) { return send(packet, std::move(legacy)); });
            return;
        }

        if (id == Id::PlayStatus && IsP671NativePlayerSpawn(body)) {
            bool allowed = false;
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = recordLocked();
                if (!record || record->p662Bootstrap.spawnForwarded || record->p662Bootstrap.spawnInFlight) return;
                auto& phase = record->p662Bootstrap;
                allowed = HasP662AuthenticatedWorldLocked(*record) && phase.canForwardSpawn();
                if (allowed) phase.spawnInFlight = true;
            }
            if (!allowed) { reject("p662_native_spawn_prerequisites"); return; }
            if (send(packet, std::string(body))) {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = recordLocked(); record && HasP662AuthenticatedWorldLocked(*record)) {
                    record->p662Bootstrap.spawnInFlight = false;
                    record->p662Bootstrap.spawnForwarded = true;
                }
            }
            return;
        }
        if (id == Id::PlayStatus && body.size() == 4 &&
            body.substr(0, 3) == std::string_view("\0\0\0", 3)) {
            const auto status = static_cast<std::uint8_t>(body[3]);
            // Known terminal values from the exact 662 reference. They never
            // advance the pack exchange; disconnect/closing remains native.
            if ((status == 1 || status == 2 || (status >= 4 && status <= 9))) {
                (void)send(packet, std::string(body));
                return;
            }
        }
        if (pack) {
            std::string legacy;
            bool allowed = false;
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = recordLocked();
                if (!record) return;
                allowed = record->p662ResourcePacks.prepareNativeSend(*pack, body, legacy);
            }
            if (!allowed) { reject("p662_pack_profile_or_order"); return; }
            if (!send(packet, std::move(legacy))) reject("p662_pack_send");
            return;
        }
        if (kind == P662BootstrapSend::NativeRegistry) {
            // Never send a modern #162 body as an old ItemComponent. Capture
            // only an exact native catalogue identity for this generation.
            if (native::Sha256Lowercase(body) != detail::kP944NativeItemRegistrySha256) {
                reject("p662_native_registry_unverified");
                return;
            }
            bool packComplete = false;
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = recordLocked();
                if (!record) return;
                packComplete = record->p662ResourcePacks.stackConfirmed();
                if (packComplete) record->p662Bootstrap.sourceRegistryObserved = true;
            }
            if (!packComplete) reject("p662_native_registry_order");
            return;
        }
        if (kind == P662BootstrapSend::StartGame) {
            const auto& start = static_cast<const StartGamePacket&>(packet);
            if (static_cast<bool>(start.mServerEnabledClientSideGeneration) ||
                !static_cast<bool>(start.mBlockNetworkIdsAreHashes)) {
                reject("p662_native_world_generation_or_block_mode_unverified");
                return;
            }
            const P2168StartGameIdentity owner{start.mRuntimeId.get().rawID, start.mEntityId.get().rawID};
            bool packComplete = false;
            {
                std::scoped_lock lock(mIngressMutex);
                const auto* record = recordLocked();
                if (!record) return;
                if (record->startGameForwarded && record->startGameRuntimeId == owner.runtime_id &&
                    record->startGamePlayerUniqueId == owner.unique_id) return;
                packComplete = record->p662ResourcePacks.stackConfirmed();
            }
            if (!packComplete) { reject("p662_start_game_order"); return; }

            const auto level = ll::service::getLevel();
            const auto items = level ? SerializeNativeItemRegistry(*level) : std::nullopt;
            const auto component = MinecraftPackets::createPacket(Id::ItemRegistryPacket);
            P662InitialWorldBodies projected;
            static_assert(static_cast<std::uint32_t>(Id::ItemRegistryPacket) == kP662ItemComponentPacketId);
            if (!level || !items || !component || component->getId() != Id::ItemRegistryPacket ||
                !CheckP671VanillaBiomeRegistry(*level) ||
                PrepareP662InitialWorld(body, projected, native::Sha256Lowercase) != StartGameConversionStatus::Converted) {
                reject("p662_start_game_profile");
                return;
            }
            detail::StartGameCursor prefix(projected.startGame.body);
            const auto unique = prefix.signed64();
            const auto runtime = prefix.var64();
            const auto* catalogue = BindP662VanillaCatalogue(*items, projected.startGame.embeddedItems,
                                                             native::Sha256Lowercase);
            if (!prefix.valid() || unique != owner.unique_id || runtime != owner.runtime_id ||
                projected.startGame.nativeRuntimeId != owner.runtime_id ||
                !projected.startGame.publishedBlockIdsAreHashes || !catalogue) {
                reject("p662_start_game_identity_or_catalogue");
                return;
            }
            P2168StartGameReservation attempt{owner};
            const auto reserved = ReserveP2168StartGame(source, selected, attempt);
            if (reserved == P2168StartGameSend::Coalesced) return;
            if (reserved != P2168StartGameSend::Reserved) { reject("p662_start_game_pair_send"); return; }
            const auto delivery = InvokeStartGame(
                [&] { return send(packet, std::move(projected.startGame.body)); },
                [&] { return send(*component, std::move(projected.itemComponents)) && current(); });
            const bool previewOverworld = readOnlyPreviewRequested &&
                static_cast<int>(start.mSettings.get().mSpawnSettings.get().dimension.get()) == 0;
            CompleteP2168StartGame(source, selected, attempt, delivery,
                P662ServerGeneratedHashPublication{catalogue, previewOverworld});
            return;
        }

        if (readOnlyPreviewRequested &&
            (kind == P662BootstrapSend::ChunkPublisher || kind == P662BootstrapSend::LevelChunk ||
             kind == P662BootstrapSend::SubChunk || kind == P662BootstrapSend::BlockUpdate)) {
            bool readOnly = false;
            bool reserved = false;
            bool needsFullSnapshot = false;
            bool witnessRequested = false;
            std::optional<P2168StartGameIdentity> owner;
            const P662CatalogueBinding* terrainCatalogue = nullptr;
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = recordLocked();
                if (!record) return;
                auto& preview = record->p662ReadOnlyTerrain;
                readOnly = preview.enabled();
                const auto& phase = record->p662Bootstrap;
                if (readOnly && HasP662AuthenticatedWorldLocked(*record) && record->startGamePlayerUniqueId) {
                    needsFullSnapshot = preview.needsFullSnapshot();
                    // Preserve 662's actual ordering: the publisher needn't
                    // wait for the directories; a block update before #113
                    // is not sent. After substitution, even an early real
                    // mutation may invalidate the displayed snapshot.
                    if (kind == P662BootstrapSend::BlockUpdate && !phase.localInitialisationForwarded &&
                        !preview.hasPendingOrPossibleAir()) return;
                    const bool terrainReady = kind == P662BootstrapSend::ChunkPublisher ||
                        (phase.terrainPermitted() &&
                         (kind != P662BootstrapSend::SubChunk || phase.levelChunkForwarded));
                    if (terrainReady) {
                        reserved = preview.beginTerrain(wireId, false, visualOptions.withholdUnprovenSubChunkRefresh());
                        witnessRequested = kind == P662BootstrapSend::SubChunk &&
                            record->p120Pre662Spawn.needsRequestedTerrain();
                        owner = P2168StartGameIdentity{record->startGameRuntimeId, *record->startGamePlayerUniqueId};
                        terrainCatalogue = record->p662Catalogue;
                    }
                }
            }
            if (readOnly) {
                const auto failed = [&] {
                    (void)withholdLeafPreview();
                    reject("p662_read_only_terrain_withheld");
                };
                if (!reserved) { failed(); return; }
                const auto terrainRecordLocked = [&]() -> IngressRecord* {
                    auto* record = recordLocked();
                    return record && owner && HasP662AuthenticatedWorldLocked(*record) &&
                        record->p662Catalogue == terrainCatalogue && record->startGameRuntimeId == owner->runtime_id &&
                        record->startGamePlayerUniqueId == owner->unique_id ? record : nullptr;
                };
                using Status = P2225ChunkConversionStatus;
                constexpr auto mode = P662OrdinaryGroundNetworkIds::StateHashes;
                const bool snapshot = kind == P662BootstrapSend::LevelChunk || kind == P662BootstrapSend::SubChunk;
                std::string target;
                const auto previewSnapshot = [&]() -> P120ReadOnlyVisualProjection {
                    if (kind == P662BootstrapSend::SubChunk && visualOptions.extended() && !witnessRequested)
                        return {};
                    auto packetOptions = visualOptions;
                    const bool firstRequested = witnessRequested && kind == P662BootstrapSend::SubChunk;
                    packetOptions.reviewedDryZombieSpawnerTail &= firstRequested;
                    packetOptions.reviewedWetPlants &= firstRequested;
                    packetOptions.retainPrimaryType2WithExplicitRender &= firstRequested;
                    packetOptions.reviewedCrossSectionWetPlants &= firstRequested;
                    packetOptions.retainWetPrimaryType2WithExplicitRender &= firstRequested;
                    packetOptions.reviewedWetSouthAnvil &= firstRequested;
                    packetOptions.reviewedDryBushAir &= firstRequested;
                    packetOptions.reviewedP662MixedSmallFernAir &= firstRequested;
                    packetOptions.reviewedWetLichenFernBush &= firstRequested;
                    packetOptions.reviewedUnusedDryFire &= firstRequested;
                    return ProjectP2225P120ReviewedOlderVisualSnapshot(kP662Protocol, wireId, body, target,
                        P120ShortPreviewPalette::StateHashes, packetOptions);
                };
                const bool compoundReply = witnessRequested && visualOptions.compoundEnabled() &&
                    kind == P662BootstrapSend::SubChunk;
                P120ReadOnlyVisualProjection result;
                if (needsFullSnapshot || compoundReply) {
                    result = previewSnapshot();
                } else if (kind == P662BootstrapSend::ChunkPublisher) {
                    if (ProjectP2225P671WorldControl(wireId, body, target)) result.status = Status::Converted;
                } else {
                    result.status = ProjectP2225P662ServerGroundTerrain(wireId, body, target, mode);
                    if (snapshot && result.status == Status::Unsupported)
                        result = previewSnapshot();
                }
                if (result.status != Status::Converted) { failed(); return; }
                const auto requestColumn = visualOptions.extended() && kind == P662BootstrapSend::LevelChunk
                    ? native::P120ProjectedDimensionedColumnRequiresSubChunks(target) : std::nullopt;
                if (visualOptions.extended() && kind == P662BootstrapSend::LevelChunk && !requestColumn) { failed(); return; }
                const bool witness = visualOptions.extended() && witnessRequested &&
                    native::P120ProjectedSubChunkProvidesTerrain(target);
                {
                    std::scoped_lock lock(mIngressMutex);
                    auto* record = terrainRecordLocked();
                    if (!record || !record->p662ReadOnlyTerrain.beforeSubmit(
                            result.replacedVisualSlot || result.usedProtectedExactTerrain)) return;
                }
                if (!send(packet, std::move(target))) { failed(); return; }
                {
                    std::scoped_lock lock(mIngressMutex);
                    auto* record = terrainRecordLocked();
                    if (record && record->p662ReadOnlyTerrain.completeSubmission()) {
                        if (kind == P662BootstrapSend::LevelChunk) {
                            record->p662Bootstrap.levelChunkForwarded = true;
                            if (requestColumn) record->p120Pre662Spawn.columnSubmitted(*requestColumn);
                        }
                        if (kind == P662BootstrapSend::ChunkPublisher) record->p662Bootstrap.chunkPublisherForwarded = true;
                        if (witness) record->p120Pre662Spawn.requestedTerrainSubmitted();
                    }
                }
                return;
            }
        }

        if (kind == P662BootstrapSend::SelfMovement) {
            static_assert(static_cast<std::uint32_t>(Id::MovePlayer) == kP662SelfMovePacketId &&
                          static_cast<std::uint32_t>(Id::SetActorMotion) == kP662SelfMotionPacketId &&
                          static_cast<std::uint32_t>(Id::CorrectPlayerMovePredictionPacket) == kP662PredictionCorrectionPacketId);
            std::uint64_t runtime = 0;
            {
                std::scoped_lock lock(mIngressMutex);
                const auto* record = recordLocked();
                if (!record || !HasP662NativeMovementLocked(*record)) return;
                runtime = record->startGameRuntimeId;
            }
            if (id != Id::CorrectPlayerMovePredictionPacket) {
                // Native broadcasts for another actor must not be treated
                // as a correction to the player this connection owns.
                std::size_t start = 0;
                if (wire::readVarUInt<std::uint64_t>(body, start) != runtime) return;
            }
            std::string target;
            const bool converted = id == Id::MovePlayer
                ? ProjectP2225SelfMoveToP662(body, runtime, target)
                : id == Id::SetActorMotion ? ProjectP2225SelfMotionToP662(body, runtime, target)
                                          : ProjectP2225PlayerCorrectionToP662(body, target);
            if (!converted) {
                reject("p662_native_self_movement_unrepresentable");
                return; // Do not silently suppress an authoritative self correction.
            }
            {
                std::scoped_lock lock(mIngressMutex);
                const auto* record = recordLocked();
                if (!record || record->startGameRuntimeId != runtime || !HasP662NativeMovementLocked(*record)) return;
            }
            (void)send(packet, std::move(target));
            return;
        }

        if (kind == P662BootstrapSend::InventoryDisplay) {
            const bool snapshot = id == Id::InventoryContent;
            const bool slot = id == Id::InventorySlot;
            const bool main = snapshot || slot;
            std::optional<std::uint32_t> window;
            if (snapshot) {
                std::size_t at = 0;
                window = wire::readVarUInt<std::uint32_t>(body, at);
            } else if (slot && !body.empty()) {
                window = static_cast<std::uint8_t>(body.front());
            }
            if (main && window && *window != 0) return; // Other windows are not this baseline.
            const P662CatalogueBinding* binding = nullptr;
            std::uint64_t runtime = 0;
            std::optional<std::uint64_t> ticket;
            const auto displayRecordLocked = [&]() -> IngressRecord* {
                auto* record = recordLocked();
                return record && HasP662AuthenticatedWorldLocked(*record) &&
                    record->p662Bootstrap.sourceRegistryObserved &&
                    (!binding || (record->p662Catalogue == binding && record->startGameRuntimeId == runtime))
                    ? record : nullptr;
            };
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = displayRecordLocked();
                if (!record) return;
                binding = record->p662Catalogue;
                runtime = record->startGameRuntimeId;
                if (main) {
                    ticket = record->p662Bootstrap.mainInventory.reserve(snapshot);
                    if (!ticket) return; // A delta cannot replace an absent or invalid baseline.
                }
            }
            std::string target;
            const auto status = snapshot ? ConvertP2225InventoryContentToP662(body, target, binding) :
                slot ? ConvertP2225InventorySlotToP662(body, target, binding) :
                       ConvertP2225EquipmentToP662(wireId, body, target, binding, runtime);
            bool allowed = false;
            if (status == P2225InventoryConversionStatus::Converted) {
                std::scoped_lock lock(mIngressMutex);
                const auto* record = displayRecordLocked();
                allowed = record && (!ticket || record->p662Bootstrap.mainInventory.canSubmit(*ticket));
            } else {
                note("p662_inventory_display_omitted");
            }
            const bool submitted = allowed && send(packet, std::move(target));
            if (ticket) {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = displayRecordLocked()) {
                    record->p662Bootstrap.mainInventory.finish(*ticket, snapshot, submitted);
                }
            }
            return; // No client inventory transaction is authorized here.
        }

        const P662CatalogueBinding* catalogue = nullptr;
        bool allowed = false;
        {
            std::scoped_lock lock(mIngressMutex);
            const auto* record = recordLocked();
            if (!record) return;
            const auto& phase = record->p662Bootstrap;
            if ((kind == P662BootstrapSend::ActorDirectory && phase.actorsForwarded) ||
                (kind == P662BootstrapSend::BiomeDirectory && phase.biomesForwarded)) return;
            if (kind == P662BootstrapSend::ActorDirectory || kind == P662BootstrapSend::BiomeDirectory) {
                // Public immutable catalogues can accompany the true native
                // #11 before the separate native PlayerConnect callback.
                allowed = record->startGameForwarded && record->p662Catalogue;
            } else {
                allowed = HasP662AuthenticatedWorldLocked(*record);
                switch (kind) {
                case P662BootstrapSend::RecipeCatalogue:
                    if (!phase.creativeForwarded) return;
                    [[fallthrough]];
                case P662BootstrapSend::CreativeCatalogue:
                    allowed &= phase.sourceRegistryObserved;
                    catalogue = record->p662Catalogue;
                    break;
                case P662BootstrapSend::LevelChunk:
                    allowed &= phase.terrainPermitted();
                    break;
                case P662BootstrapSend::SubChunk:
                    allowed &= phase.terrainPermitted() && phase.levelChunkForwarded;
                    break;
                case P662BootstrapSend::BlockUpdate:
                    if (!phase.localInitialisationForwarded) return;
                    allowed &= phase.terrainPermitted();
                    break;
                default: break;
                }
            }
        }
        if (!allowed) { reject("p662_world_phase_rejected"); return; }
        std::string target;
        using Terrain = P2225ChunkConversionStatus;
        const char* projectionFailure = "p662_world_projection_rejected";
        const auto projected = [&] {
            switch (kind) {
            case P662BootstrapSend::ActorDirectory: {
                detail::StartGameCursor cursor(body);
                if (body.size() > kStartGameBodyBudget || !detail::ReadNetworkNbtCompound(cursor) ||
                    !cursor.finished()) return false;
                detail::StartGameCursor directory(body);
                if (directory.byte() != 10 || !directory.readString().empty() ||
                    directory.byte() != 9 || directory.readString() != "idlist" ||
                    directory.byte() != 10) return false;
                const auto actors = directory.signed32();
                if (!directory.valid() || actors < 122 || actors > 256) return false;
                target.assign(P662ActorDirectoryBody());
                return !target.empty();
            }
            case P662BootstrapSend::BiomeDirectory: {
                std::string checked;
                const auto status = ConvertP2225ServerBiomesToP944(body, checked);
                if (status == P944BiomeStatus::UnsupportedGeneration) {
                    projectionFailure = "p662_native_biome_generation_present";
                }
                if (status != P944BiomeStatus::Converted) return false;
                target.assign(P662BiomeDefinitionBody());
                return !target.empty();
            }
            case P662BootstrapSend::CreativeCatalogue:
                return ConvertP2225CreativeContentToP662(body, target, catalogue) ==
                    P2225InventoryConversionStatus::Converted;
            case P662BootstrapSend::RecipeCatalogue:
                return ConvertP2225CraftingDisplayToP662(body, target, catalogue) ==
                    P2225InventoryConversionStatus::Converted;
            case P662BootstrapSend::ChunkPublisher:
            case P662BootstrapSend::InitialControl:
                return ProjectP2225P671WorldControl(wireId, body, target); // Independently equal 662 layout.
            case P662BootstrapSend::LevelChunk:
            case P662BootstrapSend::SubChunk:
            case P662BootstrapSend::BlockUpdate:
                return ProjectP2225P662ServerGroundTerrain(wireId, body, target, P662OrdinaryGroundNetworkIds::StateHashes) ==
                    Terrain::Converted;
            default: return false;
            }
        };
        if (!projected()) {
            if (kind == P662BootstrapSend::RecipeCatalogue) {
                note("p662_recipe_catalogue_omitted");
                return;
            }
            reject(projectionFailure);
            return;
        }
        if (!send(packet, std::move(target))) return;
        std::scoped_lock lock(mIngressMutex);
        if (auto* record = recordLocked(); record && record->startGameForwarded) {
            auto& phase = record->p662Bootstrap;
            switch (kind) {
            case P662BootstrapSend::ActorDirectory: phase.actorsForwarded = true; break;
            case P662BootstrapSend::BiomeDirectory: phase.biomesForwarded = true; break;
            case P662BootstrapSend::CreativeCatalogue:
                if (HasP662AuthenticatedWorldLocked(*record) && record->p662Catalogue == catalogue)
                    phase.creativeForwarded = true;
                break;
            case P662BootstrapSend::ChunkPublisher:
                if (HasP662AuthenticatedWorldLocked(*record)) phase.chunkPublisherForwarded = true;
                break;
            case P662BootstrapSend::LevelChunk:
                if (HasP662AuthenticatedWorldLocked(*record)) phase.levelChunkForwarded = true;
                break;
            default: break;
            }
        }
    } catch (...) {
        (void)withholdLeafPreview();
        reject("p662_native_send_failure");
    }
}

MagicStar::IngressRecord* MagicStar::FindP671PackRecordLocked(const LatestConnectionSelection& selected) {
    if (selected.protocol != 671) return nullptr;
    auto* record = FindLegacyWorldRecord(selected.connection_identity, selected);
    if (!record || record->transport != NetworkIdentifier::Type::RakNet) return nullptr;
    const auto session = mSessions.lookup(record->identity.ownerKey);
    if (!session || session->protocol != 671 || session->connectionToken != record->identity.connectionToken ||
        (session->state != SessionState::LoginForwarded && session->state != SessionState::Authenticated))
        return nullptr;
    return record;
}

bool MagicStar::HasP671AuthenticatedWorldLocked(const IngressRecord& record) {
    return record.protocol == 671 && record.p671ResourcePacks.stackConfirmed() &&
           record.p671ServerGeneratedHashesSubmitted && record.startGameForwarded &&
           record.startGameRuntimeId != 0 && record.authenticated_player &&
           record.authenticated_player->runtime_id == record.startGameRuntimeId &&
           mSessions.isAuthenticated(record.identity.ownerKey, record.identity.connectionToken, 671);
}

bool MagicStar::HasP671NativeMovementLocked(const IngressRecord& record) {
    return record.p671PlayerSpawnSent && record.p671InitialisedForwarded &&
           record.p671NativeInitialized && HasP671AuthenticatedWorldLocked(record);
}

void MagicStar::SendP671Packet(NetworkIdentifier const& source, Packet const& packet, SubClientId subId,
                              LatestConnectionSelection const& selected, native::PacketSend const& origin) {
    const auto current = [&] { return IsCurrentLegacyWorldSelection(source, selected) &&
        origin.matchesRecipient(*this, source, packet, subId, selected); };
    const auto reject = [&] { rejectLatestStartGame(source, subId, selected); };
    if (selected.protocol != 671 || subId != SubClientId::PrimaryClient || isStopping() ||
        packet.mSenderSubId != SubClientId::PrimaryClient || !current()) return;
    const auto packetId = static_cast<std::uint32_t>(packet.getId());
    if (packetId == kP120PlainTitlePacketId) {
        ForwardP120NativePlainTitle(mIngressMutex, 671, packet,
            [&] { return FindP671PackRecordLocked(selected); },
            [&](const IngressRecord& record) { return HasP671NativeMovementLocked(record); },
            [&](const Packet& framed) { origin(source, framed, subId); });
        return;
    }
    const auto kind = P671WorldSendKind(packetId);
    const auto packKind = P671PackServerKind(packetId);
    const bool nativeHandshake = packet.getId() == Id::ServerToClientHandshake;
    // Distinct from admission and persistent only for this process.
    static const bool leafPreviewRequested =
        native::DiagnosticRequested("MAGICSTAR_P671_REVIEWED_LEAF_VISUAL_AIR");
    static const bool plantPreviewRequested =
        native::DiagnosticRequested("MAGICSTAR_P671_REVIEWED_PLANT_VISUAL");
    static const bool primaryHeightRequested =
        native::DiagnosticRequested("MAGICSTAR_P671_KEEP_PRIMARY_HEIGHTMAP");
    static const bool explicitRenderPrimaryRequested =
        native::DiagnosticRequested("MAGICSTAR_P671_KEEP_PRIMARY_WITH_EXPLICIT_RENDER");
    static const bool exactWaterOverlayRequested =
        native::DiagnosticRequested("MAGICSTAR_P671_REVIEWED_EXACT_WATER_OVERLAY");
    static const bool reviewedDrySpawnerTailRequested =
        native::DiagnosticRequested("MAGICSTAR_P671_REVIEWED_DRY_SPAWNER_TAIL");
    static const bool reviewedWetPlantsRequested =
        native::DiagnosticRequested("MAGICSTAR_P671_REVIEWED_EXACT_WET_PLANTS");
    static const bool keepPrimaryType2Requested =
        native::DiagnosticRequested("MAGICSTAR_P671_KEEP_TYPE2_PRIMARY_WITH_EXPLICIT_RENDER");
    static const bool crossSectionWetPlantsRequested =
        native::DiagnosticRequested("MAGICSTAR_P671_REVIEWED_CROSS_SECTION_WET_PLANTS");
    static const bool wetPrimaryType2Requested =
        native::DiagnosticRequested("MAGICSTAR_P671_KEEP_WET_TYPE2_PRIMARY_WITH_EXPLICIT_RENDER");
    static const bool wetSouthAnvilRequested =
        native::DiagnosticRequested("MAGICSTAR_P671_REVIEWED_WET_SOUTH_ANVIL");
    static const bool dryBushAirRequested =
        native::DiagnosticRequested("MAGICSTAR_P671_REVIEWED_DRY_BUSH_AIR");
    static const bool wetSmallFernVisualRequested =
        native::DiagnosticRequested("MAGICSTAR_P671_REVIEWED_WET_SMALL_FERN_VISUAL");
    static const bool wetLichenMask1Requested =
        native::DiagnosticRequested("MAGICSTAR_P671_REVIEWED_WET_LICHEN_MASK1");
    static const bool mixedDryLeafAirRequested =
        native::DiagnosticRequested("MAGICSTAR_P671_REVIEWED_MIXED_DRY_LEAF_AIR");
    static const bool wetLichenFernBushRequested =
        native::DiagnosticRequested("MAGICSTAR_P671_REVIEWED_WET_LICHEN_FERN_BUSH");
    static const bool reviewedUnusedDryFireRequested =
        native::DiagnosticRequested("MAGICSTAR_P671_REVIEWED_UNUSED_DRY_FIRE");
    const bool readOnlyPreviewRequested = leafPreviewRequested || plantPreviewRequested ||
        explicitRenderPrimaryRequested || exactWaterOverlayRequested;
    const auto withholdVisualPreview = [&]() noexcept {
        if (!readOnlyPreviewRequested) return;
        try {
            std::scoped_lock lock(mIngressMutex);
            if (auto* record = FindP671PackRecordLocked(selected); record && record->p671ReadOnlyTerrain.enabled())
                record->p671ReadOnlyTerrain.withhold();
        } catch (...) {} // The existing rejection route still runs.
    };
    if (!nativeHandshake && !packKind && kind == P671WorldSend::Unsupported) {
        // Only discard optional presentation packets with no 671 equivalent.
        if (packetId == 316 || packetId == 320) return;
        // Unreviewed block/entity deltas and dimension changes remain
        // unsupported. Do not continue an already substituted preview.
        withholdVisualPreview();
        reject();
        return;
    }
    static const auto registryOrder = P671NativeRegistryOrderPolicy::PermitReviewedHelixOrder;
    try {
        if (nativeHandshake) {
            // #3 has the same opaque length-prefixed field on 671 and 2225.
            // Use the original send: do not serialize, inspect, replace, or
            // log its credential material in this adapter.
            bool permitted = false;
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = FindP671PackRecordLocked(selected);
                if (!record) return;
                permitted = record->p671ResourcePacks.beginNativeHandshakeSend();
            }
            if (!permitted) { reject(); return; }
            if (current()) origin(source, packet, subId);
            return;
        }
        BinaryStream stream;
        packet.write(stream);
        const auto body = std::string_view(stream.mBuffer);
        const auto send = [&](Packet const& base, std::string payload) {
            if (!current()) return false;
            const P1001BodyPacket wirePacket(base, std::move(payload));
            origin(source, wirePacket, subId);
            return true;
        };

        if (packet.getId() == Id::PlayStatus && IsP671NativePlayerSpawn(body)) {
            // Never synthesize a spawn or mark it because the client asked.
            // Keep LoginSuccess handled by the distinct pack state below.
            bool permitted = false;
            {
                std::scoped_lock lock(mIngressMutex);
                const auto* record = FindP671PackRecordLocked(selected);
                if (!record || record->p671PlayerSpawnSent) return;
                permitted = HasP671AuthenticatedWorldLocked(*record) && record->p671ActorDirectorySent &&
                            record->p671BiomeDirectorySent && record->p671LevelChunkSent;
            }
            if (!permitted) { reject(); return; }
            if (send(packet, std::string(body))) {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = FindP671PackRecordLocked(selected); record && HasP671AuthenticatedWorldLocked(*record))
                    record->p671PlayerSpawnSent = true;
            }
            return;
        }

        if (packKind) {
            std::string projected;
            bool accepted = false;
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = FindP671PackRecordLocked(selected);
                if (!record) return;
                accepted = record->p671ResourcePacks.prepareNativeSend(*packKind, body, projected);
            }
            if (!accepted) {
                static native::LegacyPacketObservation observation;
                observation.note(getSelf(), 671, packetId, "pack_profile_or_order_rejected");
                reject();
                return;
            }
            if (!send(packet, std::move(projected))) reject();
            return;
        }

        if (kind == P671WorldSend::NativeRegistry) {
            // The replacement must have come with this generation's StartGame.
            // It is not the newer native registry even though the ID agrees.
            if (!VerifyP671NativeRegistryOrder(body, native::Sha256Lowercase, registryOrder)) reject();
            return;
        }
        if (kind == P671WorldSend::StartGame) {
            bool stackConfirmed = false;
            {
                std::scoped_lock lock(mIngressMutex);
                const auto* record = FindP671PackRecordLocked(selected);
                if (!record) return;
                stackConfirmed = record->p671ResourcePacks.stackConfirmed();
            }
            if (!stackConfirmed) { reject(); return; }
            const auto& start = static_cast<const StartGamePacket&>(packet);
            if (static_cast<bool>(start.mServerEnabledClientSideGeneration) ||
                !static_cast<bool>(start.mBlockNetworkIdsAreHashes)) {
                reject(); // This lab accepts a true server-generated hashed world, not a flag rewrite.
                return;
            }
            const P2168StartGameIdentity player{start.mRuntimeId.get().rawID, start.mEntityId.get().rawID};
            P671InitialWorldBodies projected;
            const auto level = ll::service::getLevel();
            const auto currentItems = level ? SerializeNativeItemRegistry(*level) : std::nullopt;
            const auto componentPacket = MinecraftPackets::createPacket(Id::ItemRegistryPacket);
            static_assert(detail::kP944NativeItemRegistrySha256 == detail::kP2168ItemRegistrySourceSha256);
            if (!currentItems || !componentPacket || componentPacket->getId() != Id::ItemRegistryPacket ||
                !CheckP671VanillaBiomeRegistry(*level) ||
                !PrepareP671InitialWorld(body, native::Sha256Lowercase, projected) ||
                !projected.source.hashes || projected.source.client_generation ||
                !MatchesNativeStartGame(projected.startGame, start, projected.source)) {
                reject();
                return;
            }
            const auto* inventory = BindP671VanillaInventoryDisplay(
                *currentItems, projected.embeddedItems, native::Sha256Lowercase, registryOrder);
            if (!inventory) { reject(); return; }
            {
                std::scoped_lock lock(mIngressMutex);
                const auto* record = FindLegacyWorldRecord(selected.connection_identity, selected);
                if (!record || (record->startGameForwarded && record->startGameRuntimeId == player.runtime_id &&
                                record->startGamePlayerUniqueId == player.unique_id)) return;
            }
            P2168StartGameReservation attempt{player};
            const auto reservation = ReserveP2168StartGame(source, selected, attempt);
            if (reservation == P2168StartGameSend::Coalesced) return;
            if (reservation != P2168StartGameSend::Reserved) { reject(); return; }
            const auto delivery = InvokeStartGame(
                [&] { return send(packet, std::move(projected.startGame)); },
                [&] { return send(*componentPacket, std::move(projected.itemComponents)) && current(); });
            const bool previewOverworld = (readOnlyPreviewRequested || primaryHeightRequested) &&
                static_cast<int>(start.mSettings.get().mSpawnSettings.get().dimension.get()) == 0;
            CompleteP2168StartGame(source, selected, attempt, delivery,
                P671ServerGeneratedHashPublication{inventory, previewOverworld && leafPreviewRequested,
                    previewOverworld && plantPreviewRequested, previewOverworld && primaryHeightRequested,
                    previewOverworld && explicitRenderPrimaryRequested, previewOverworld && exactWaterOverlayRequested});
            return;
        }

        if (readOnlyPreviewRequested && kind == P671WorldSend::Terrain) {
            bool readOnly = false;
            bool reserved = false;
            bool needsFullSnapshot = false;
            bool firstRequestedTerrain = false;
            P671ReadOnlyVisualOptions visuals;
            const auto recordVisuals = [](const IngressRecord& record) {
                return P671ReadOnlyVisualOptions{
                    record.p671LeafPreview, record.p671PlantPreview, record.p671PrimaryHeightPreview,
                    record.p671ExplicitRenderPrimaryPreview, record.p671ExactWaterOverlayPreview,
                    // Use the already-published Overworld compound request
                    // witness; this setting never arms a session by itself.
                    reviewedDrySpawnerTailRequested &&
                        (record.p671ExplicitRenderPrimaryPreview || record.p671ExactWaterOverlayPreview),
                    reviewedWetPlantsRequested && record.p671ExactWaterOverlayPreview,
                    keepPrimaryType2Requested &&
                        (record.p671ExplicitRenderPrimaryPreview || record.p671ExactWaterOverlayPreview),
                    crossSectionWetPlantsRequested && record.p671ExactWaterOverlayPreview,
                    wetPrimaryType2Requested && record.p671ExactWaterOverlayPreview,
                    wetSouthAnvilRequested && record.p671ExactWaterOverlayPreview,
                    dryBushAirRequested && record.p671ExactWaterOverlayPreview,
                    wetSmallFernVisualRequested && record.p671ExactWaterOverlayPreview &&
                        record.p671ExplicitRenderPrimaryPreview,
                    wetLichenMask1Requested && record.p671ExactWaterOverlayPreview,
                    mixedDryLeafAirRequested && record.p671ExactWaterOverlayPreview,
                    wetLichenFernBushRequested && record.p671ExactWaterOverlayPreview &&
                        record.p671ExplicitRenderPrimaryPreview,
                    reviewedUnusedDryFireRequested && record.p671ExactWaterOverlayPreview &&
                        record.p671ExplicitRenderPrimaryPreview};
            };
            std::optional<P2168StartGameIdentity> terrainOwner;
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = FindP671PackRecordLocked(selected);
                if (!record) return;
                readOnly = record->p671ReadOnlyTerrain.enabled();
                if (readOnly && HasP671AuthenticatedWorldLocked(*record) && record->startGamePlayerUniqueId &&
                    record->p671ActorDirectorySent && record->p671BiomeDirectorySent &&
                    (packet.getId() != Id::SubChunkPacket || record->p671LevelChunkSent)) {
                    visuals = recordVisuals(*record);
                    needsFullSnapshot = record->p671ReadOnlyTerrain.needsFullSnapshot();
                    firstRequestedTerrain = visuals.compoundEnabled() && packet.getId() == Id::SubChunkPacket &&
                        record->p671TerrainWitness.needsRequestedTerrain();
                    // No client receipt: a possible protected view cannot be
                    // refreshed by guessing that another #174 is accepted.
                    reserved = record->p671ReadOnlyTerrain.beginTerrain(
                        packetId, false, visuals.plants || visuals.compoundEnabled());
                    terrainOwner = P2168StartGameIdentity{record->startGameRuntimeId, *record->startGamePlayerUniqueId};
                }
            }
            if (readOnly) {
                const auto terrainFailed = [&] {
                    withholdVisualPreview();
                    reject();
                };
                if (!reserved) { terrainFailed(); return; }
                const auto terrainRecordLocked = [&]() -> IngressRecord* {
                    auto* record = FindP671PackRecordLocked(selected);
                    return record && terrainOwner && HasP671AuthenticatedWorldLocked(*record) &&
                        visuals == recordVisuals(*record) &&
                        (!firstRequestedTerrain || record->p671TerrainWitness.needsRequestedTerrain()) &&
                        record->p671ActorDirectorySent && record->p671BiomeDirectorySent &&
                        record->startGameRuntimeId == terrainOwner->runtime_id &&
                        record->startGamePlayerUniqueId == terrainOwner->unique_id ? record : nullptr;
                };
                using Status = P2225ChunkConversionStatus;
                constexpr auto mode = P671OrdinaryGroundNetworkIds::StateHashes;
                const bool snapshot = packet.getId() == Id::FullChunkData || packet.getId() == Id::SubChunkPacket;
                std::string projected;
                const auto preview = [&] {
                    auto packetOptions = visuals;
                    // Without the real request-stage witness, only the
                    // preexisting dry route may be considered. No new
                    // option can affect an inline #58, #21 or control frame.
                    packetOptions.retainPrimaryWhenBothExplicit &= firstRequestedTerrain;
                    packetOptions.exactTwoLayerWater &= firstRequestedTerrain;
                    packetOptions.reviewedDrySpawnerTail &= firstRequestedTerrain;
                    packetOptions.reviewedWetPlants &= firstRequestedTerrain;
                    packetOptions.retainPrimaryType2WithExplicitRender &= firstRequestedTerrain;
                    packetOptions.reviewedCrossSectionWetPlants &= firstRequestedTerrain;
                    packetOptions.retainWetPrimaryType2WithExplicitRender &= firstRequestedTerrain;
                    packetOptions.reviewedWetSouthAnvil &= firstRequestedTerrain;
                    packetOptions.reviewedDryBushAir &= firstRequestedTerrain;
                    packetOptions.reviewedWetSmallFernVisual &= firstRequestedTerrain;
                    packetOptions.reviewedWetLichenMask1 &= firstRequestedTerrain;
                    packetOptions.reviewedMixedDryLeafAir &= firstRequestedTerrain;
                    packetOptions.reviewedWetLichenFernBush &= firstRequestedTerrain;
                    packetOptions.reviewedUnusedDryFire &= firstRequestedTerrain;
                    return ProjectP2225P671ReviewedDryVisualSnapshot(packetId, body, projected, mode, packetOptions);
                };
                P671ReadOnlyVisualProjection result;
                if (firstRequestedTerrain || needsFullSnapshot) {
                    // This selected first compound reply must satisfy its own
                    // layer/tail policy; never fall back to the broader strict writer.
                    result = preview();
                } else if (packetId == 121) {
                    if (ProjectP2225P671WorldControl(packetId, body, projected)) result.status = Status::Converted;
                } else {
                    result.status = ProjectP2225P671ServerGroundTerrain(packetId, body, projected, mode);
                    if (snapshot && result.status == Status::Unsupported)
                        result = preview();
                }
                if (result.status != Status::Converted) { terrainFailed(); return; }
                const bool column = packet.getId() == Id::FullChunkData;
                const auto requestColumn = visuals.compoundEnabled() && column
                    ? native::P120ProjectedDimensionedColumnRequiresSubChunks(projected) : std::nullopt;
                if (visuals.compoundEnabled() && column && !requestColumn) { terrainFailed(); return; }
                const bool terrainWitness = firstRequestedTerrain && native::P120ProjectedSubChunkProvidesTerrain(projected);
                if (result.usedProtectedCompatibility && !terrainWitness) { terrainFailed(); return; }
                {
                    // Serialize the before-submit transition against another
                    // terrain frame. Never hold the lock across native send.
                    std::scoped_lock lock(mIngressMutex);
                    auto* record = terrainRecordLocked();
                    if (!record || !record->p671ReadOnlyTerrain.beforeSubmit(
                            result.replacedVisualSlot || result.usedProtectedCompatibility)) return;
                }
                if (!send(packet, std::move(projected))) { terrainFailed(); return; }
                {
                    std::scoped_lock lock(mIngressMutex);
                    auto* record = terrainRecordLocked();
                    if (record && record->p671ReadOnlyTerrain.completeSubmission()) {
                        if (column) {
                            record->p671LevelChunkSent = true;
                            if (requestColumn) record->p671TerrainWitness.columnSubmitted(*requestColumn);
                        }
                        if (terrainWitness) record->p671TerrainWitness.requestedTerrainSubmitted();
                    }
                }
                return;
            }
        }

        if (kind == P671WorldSend::RecipeDisplay) {
            const auto id = packet.getId();
            const bool directory = id == Id::CraftingData;
            P2168RecipeState::Catalog published;
            const P671InventoryDisplayBinding* inventory = nullptr;
            const auto recordLocked = [&]() -> IngressRecord* {
                auto* record = FindP671PackRecordLocked(selected);
                return record && HasP671AuthenticatedWorldLocked(*record) && record->p671InventoryDisplay &&
                       (!inventory || inventory == record->p671InventoryDisplay) ? record : nullptr;
            };
            const auto invalidate = [](IngressRecord& record) {
                ++record.p671RecipeDeliveryRevision;
                record.p671_recipes.close();
            };
            if (body.size() > kP2225InventoryBodyBudget) {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = recordLocked(); directory && record) invalidate(*record);
                return;
            }
            auto pending = std::make_unique<P1001BodyPacket>(packet, std::string(body));
            std::uint64_t revision = 0;
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = recordLocked();
                if (!record) return;
                inventory = record->p671InventoryDisplay;
                const auto phase = record->p671_recipes.route(directory ? RecipeTraffic::Directory : RecipeTraffic::Unlocks,
                                                              pending, published);
                if (phase != RecipeRoute::Ready) {
                    if (phase == RecipeRoute::Rejected && directory) invalidate(*record);
                    return;
                }
                revision = ++record->p671RecipeDeliveryRevision;
            }
            const auto senderLocked = [&]() -> IngressRecord* {
                auto* record = recordLocked();
                return record && record->p671RecipeDeliveryRevision == revision ? record : nullptr;
            };
            while (pending) {
                std::string target;
                P2168RecipeState::Catalog delivered;
                const bool isDirectory = pending->getId() == Id::CraftingData;
                P671InventoryStatus status = P671InventoryStatus::Unsupported;
                if (isDirectory) {
                    auto next = published ? std::make_shared<P671RecipeNameCatalogue>(*published)
                                          : std::make_shared<P671RecipeNameCatalogue>();
                    status = ConvertP2225CraftingDisplayToP671(pending->body(), target, inventory, nullptr, next.get());
                    if (status == P671InventoryStatus::Converted) delivered = std::move(next);
                } else if (published) {
                    status = ConvertP2225RecipeUnlocksToP671(pending->body(), target, *published);
                }
                if (status == P671InventoryStatus::Converted) {
                    {
                        std::scoped_lock lock(mIngressMutex);
                        if (!senderLocked()) return;
                    }
                    if (!send(*pending, std::move(target))) return;
                } else {
                    static native::LegacyPacketObservation observation;
                    observation.note(getSelf(), 671, static_cast<std::uint32_t>(pending->getId()),
                                     "recipe_display_omitted");
                    if (isDirectory) {
                        // A discarded authoritative directory may supersede
                        // the old views; never unlock against stale names.
                        std::scoped_lock lock(mIngressMutex);
                        if (auto* record = senderLocked()) invalidate(*record);
                        return;
                    }
                }
                pending.reset();
                std::scoped_lock lock(mIngressMutex);
                auto* record = senderLocked();
                if (!record) return;
                record->p671_recipes.advance(std::move(delivered), pending, published);
            }
            return;
        }

        if (kind == P671WorldSend::InventoryDisplay) {
            const auto id = packet.getId();
            const bool isSnapshot = id == Id::InventoryContent;
            const bool isSlot = id == Id::InventorySlot;
            const bool isCreative = id == Id::CreativeContent;
            const bool isHotbar = id == Id::PlayerHotbar;
            // The window ID identifies *which display* could have been
            // invalidated; the actual writer still verifies the whole body.
            std::optional<std::uint32_t> window;
            if (isSnapshot) {
                std::size_t offset = 0;
                window = wire::readVarUInt<std::uint32_t>(body, offset);
            } else if (isSlot && !body.empty()) {
                window = static_cast<std::uint8_t>(body.front());
            }
            const bool mainState = (isSnapshot || isSlot) && (!window || *window == 0);
            std::uint64_t revision = 0;
            std::uint64_t runtime = 0;
            const P671InventoryDisplayBinding* inventory = nullptr;
            {
                std::scoped_lock lock(mIngressMutex);
                auto* record = FindP671PackRecordLocked(selected);
                if (!record || !HasP671AuthenticatedWorldLocked(*record) || !record->p671InventoryDisplay)
                    return;
                inventory = record->p671InventoryDisplay;
                runtime = record->startGameRuntimeId;
                if (mainState && (isSnapshot || !record->p671MainInventoryPublished)) {
                    ++record->p671MainInventoryRevision;
                    record->p671MainInventoryPublished = false;
                    if (isSlot) return; // Do not send a delta against a missing or partial snapshot.
                }
                revision = record->p671MainInventoryRevision;
            }
            std::string target;
            const auto status = isSnapshot ? ConvertP2225InventoryContentToP671(body, target, inventory)
                : isSlot ? ConvertP2225InventorySlotToP671(body, target, inventory)
                : isCreative ? ConvertP2225CreativeContentToP671(body, target, inventory)
                : isHotbar ? (ProjectP2225P671Hotbar(body, target) ? P671InventoryStatus::Converted
                                                                  : P671InventoryStatus::Unsupported)
                : ConvertP2225EquipmentToP671(packetId, body, target, inventory, runtime);
            const auto displayRecordLocked = [&]() -> IngressRecord* {
                auto* record = FindP671PackRecordLocked(selected);
                return record && HasP671AuthenticatedWorldLocked(*record) &&
                       record->p671InventoryDisplay == inventory && record->startGameRuntimeId == runtime
                    ? record : nullptr;
            };
            if (status != P671InventoryStatus::Converted) {
                if (mainState && isSlot) {
                    std::scoped_lock lock(mIngressMutex);
                    if (auto* record = displayRecordLocked()) {
                        ++record->p671MainInventoryRevision;
                        record->p671MainInventoryPublished = false;
                    }
                }
                // Display-only path: suppress unsupported native data. Don't
                // clear items, send a partial inventory, or reopen slot deltas
                // until a full representable snapshot arrives.
                static native::LegacyPacketObservation observation;
                observation.note(getSelf(), 671, packetId, "inventory_display_omitted");
                return;
            }
            {
                std::scoped_lock lock(mIngressMutex);
                const auto* record = displayRecordLocked();
                if (!record || (mainState && record->p671MainInventoryRevision != revision) ||
                    (isSlot && !record->p671MainInventoryPublished)) return;
            }
            if (send(packet, std::move(target)) && isSnapshot) {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = displayRecordLocked(); record && record->p671MainInventoryRevision == revision)
                    record->p671MainInventoryPublished = true;
            }
            return;
        }

        bool permitted = false;
        std::uint64_t playerRuntime = 0;
        std::int64_t playerUnique = 0;
        std::string playerUuid;
        std::optional<P2168StartGameIdentity> subChunkOwner;
        bool keepPrimaryHeight = false;
        bool usedPrimaryHeightPilot = false;
        {
            std::scoped_lock lock(mIngressMutex);
            const auto* record = FindLegacyWorldRecord(selected.connection_identity, selected);
            if (!record) return;
            const P671DirectoryPublication phase{record->p671ActorDirectorySent, record->p671BiomeDirectorySent};
            if (phase.isPublished(kind)) return;
            permitted = phase.permits(kind, record->startGameForwarded);
            if (kind == P671WorldSend::Text || kind == P671WorldSend::Terrain || kind == P671WorldSend::WorldRules) {
                permitted &= HasP671AuthenticatedWorldLocked(*record);
            }
            if (packet.getId() == Id::SubChunkPacket && permitted) {
                permitted = record->p671LevelChunkSent && record->startGamePlayerUniqueId.has_value();
                if (permitted) {
                    subChunkOwner = P2168StartGameIdentity{record->startGameRuntimeId, *record->startGamePlayerUniqueId};
                    keepPrimaryHeight = record->p671PrimaryHeightPreview;
                }
            }
            if (kind == P671WorldSend::Movement) {
                permitted &= HasP671NativeMovementLocked(*record);
                playerRuntime = record->startGameRuntimeId;
            }
            if (kind == P671WorldSend::PlayerState || kind == P671WorldSend::PlayerRoster) {
                permitted &= HasP671AuthenticatedWorldLocked(*record);
                playerRuntime = record->startGameRuntimeId;
                playerUnique = record->startGamePlayerUniqueId.value_or(0);
                if (permitted && kind == P671WorldSend::PlayerRoster)
                    playerUuid = record->authenticated_player->uuid;
            }
        }
        std::string target;
        const auto project = [&] {
            switch (packet.getId()) {
            case Id::MovePlayer: return ProjectP2225SelfMoveToP671(body, playerRuntime, target);
            case Id::SetActorMotion: return ProjectP2225SelfMotionToP671(body, playerRuntime, target);
            case Id::UpdateAttributes: return ProjectP2225SelfAttributesToP671(body, playerRuntime, target);
            case Id::GameRulesChanged: return ProjectP2225P671GameRules(body, target);
            case Id::UpdateBlock:
            case Id::FullChunkData:
            case Id::SubChunkPacket: {
                using Status = P2225ChunkConversionStatus;
                constexpr auto mode = P671OrdinaryGroundNetworkIds::StateHashes;
                const auto ordinary = ProjectP2225P671ServerGroundTerrain(packetId, body, target, mode);
                if (ordinary == Status::Converted) return true;
                if (!keepPrimaryHeight || packet.getId() != Id::SubChunkPacket || ordinary != Status::Unsupported)
                    return false;
                const auto pilot = ProjectP2225P671ReviewedDryVisualSnapshot(packetId, body, target, mode,
                    {.retainPrimaryHeight = true});
                usedPrimaryHeightPilot = pilot.status == Status::Converted;
                return usedPrimaryHeightPilot;
            }
            case Id::UpdateAbilitiesPacket: return ProjectP2225SelfAbilitiesToP671(body, playerUnique, target);
            case Id::SetActorData: return ProjectP2225SelfMetadataToP671(body, playerRuntime, target);
            case Id::PlayerList:
                return ProjectP2225SelfRosterToP671(body, playerUuid, playerUnique, target) ==
                    PlayerListConversionStatus::Converted;
            default: return ProjectP671LabNotification(packet.getId(), body, target);
            }
        };
        if (!permitted || !project()) {
            if (kind == P671WorldSend::PlayerRoster || packet.getId() == Id::SetActorData ||
                kind == P671WorldSend::Text || kind == P671WorldSend::WorldRules) {
                // Don't substitute another identity, guess native metadata, or
                // replace withheld chat with unfiltered text.
                static native::LegacyPacketObservation observation;
                observation.note(getSelf(), 671, packetId, kind == P671WorldSend::PlayerRoster
                    ? "roster_display_omitted" : kind == P671WorldSend::Text
                    ? "chat_display_omitted" : kind == P671WorldSend::WorldRules
                    ? "world_rules_omitted" : "self_metadata_omitted");
                return;
            }
            reject();
            return;
        }
        if (subChunkOwner) {
            // This #174 (including any reviewed block entity) must still
            // belong to the same native authenticated StartGame generation.
            std::scoped_lock lock(mIngressMutex);
            const auto* record = FindP671PackRecordLocked(selected);
            if (!record || !HasP671AuthenticatedWorldLocked(*record) || !record->p671LevelChunkSent ||
                !record->p671ActorDirectorySent || !record->p671BiomeDirectorySent ||
                (usedPrimaryHeightPilot && !record->p671PrimaryHeightPreview) ||
                record->startGameRuntimeId != subChunkOwner->runtime_id ||
                record->startGamePlayerUniqueId != subChunkOwner->unique_id) return;
        }
        // A real self add updates (and a real self removal clears) the
        // optional author binding. An empty roster update leaves it alone.
        const bool rosterChange = kind == P671WorldSend::PlayerRoster && target.size() > 2;
        auto chatIdentity = rosterChange ? ReadP671SelfChatIdentity(target) : std::nullopt;
        if (!send(packet, std::move(target))) return;
        if (rosterChange) {
            std::scoped_lock lock(mIngressMutex);
            if (auto* record = FindP671PackRecordLocked(selected);
                record && HasP671AuthenticatedWorldLocked(*record) &&
                record->startGameRuntimeId == playerRuntime && record->startGamePlayerUniqueId == playerUnique &&
                record->authenticated_player->uuid == playerUuid) {
                record->p671ChatIdentity = std::move(chatIdentity);
            }
        }
        if (kind == P671WorldSend::ActorDirectory || kind == P671WorldSend::BiomeDirectory ||
            packet.getId() == Id::FullChunkData) {
            std::scoped_lock lock(mIngressMutex);
            if (auto* record = FindP671PackRecordLocked(selected)) {
                P671DirectoryPublication phase{record->p671ActorDirectorySent, record->p671BiomeDirectorySent};
                phase.publish(kind);
                record->p671ActorDirectorySent = phase.actors;
                record->p671BiomeDirectorySent = phase.biomes;
                if (packet.getId() == Id::FullChunkData) record->p671LevelChunkSent = true;
            }
        }
    } catch (...) { withholdVisualPreview(); reject(); }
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
    if (selected.protocol == 685 && wireId < 1024) {
        static native::LegacyPacketObservation outgoing;
        outgoing.note(getSelf(), selected.protocol, wireId, "sending");
    }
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
    if ((OmitP975ServerPacket(wireId) && !(selected.protocol == 685 && wireId == 16)) ||
        (is924 && IsP944OnlyPacket(wireId)) ||
        (p121 && id == Id::VoxelShapesPacket) ||
        IsUnavailableEarlyP121Packet(selected.protocol, wireId)) { omit(); return; }

    try {
        native::LegacyPacketBodyStream packetStream(id, mTranslationCache.get());
        auto& stream = packetStream.stream();
        std::shared_ptr<const P944InventoryWindow> window;
        P944InventoryWindow projectedWindow;
        const auto invoke = [&](Packet const& outgoing, std::size_t projectedSize = 0) {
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
#if MAGICSTAR_MANAGED_RAKNET_LAB
            if (selected.protocol == 712 && native::ObserveP121Login(selected.protocol)) {
                // Bound the trace to the first few sends after a trade, without recording payloads.
                static thread_local std::uint64_t tradeSequence{};
                static thread_local unsigned remaining{};
                if (id == Id::UpdateTrade) {
                    tradeSequence = selected.sequence;
                    remaining = 32;
                }
                if (remaining && tradeSequence == selected.sequence) {
                    --remaining;
                    try {
                        getSelf().getLogger().info("MagicStar trade_tx sequence={} packet_id={} bytes={}",
                            selected.sequence, wireId, projectedSize ? projectedSize : stream.mBuffer.size());
                    } catch (...) {}
                }
            }
#endif
            origin(source, outgoing, subId);
            return true;
        };
        const auto send = [&](Packet const& original, std::string target, TranslationCacheAccess::Body shared = {}) {
            if (!current()) return false;
            if (shared) {
                const auto size = shared->size();
                const P1001BodyPacket converted(std::move(shared), original);
                return invoke(converted, size);
            } else {
                const auto size = target.size();
                const P1001BodyPacket converted(original, std::move(target));
                return invoke(converted, size);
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
        // The legacy client already swings locally on interaction. Never cache a recipient-specific omission.
        if (p121 && selected.protocol <= 860 && id == Id::Animate &&
            IsP121SelfInteractionSwing(body, selected.recipientRuntimeId)) return;
        if (id == Id::PlayerEnchantOptions) {
            if (!DispatchLegacyEnchantOptions(selected.protocol, body,
                    [&](std::string target) { return send(packet, std::move(target)); })) omit();
            return;
        }
        const TranslationCacheAccess cache{mTranslationCache.get(), selected.protocol, wireId, body};
        std::string target;
        if (p121 && selected.protocol <= 729 && wireId == 85) {
            if (ConvertEarlyP121Transfer(selected.protocol, body, target)) (void)send(packet, std::move(target));
            else omit();
            return;
        }
        if (selected.protocol == 685) {
            if (const auto projected = ProjectP685Notification(wireId, body, target, selected.p944_item_binding.get())) {
                if (*projected) (void)send(packet, std::move(target));
                else omit();
                return;
            }
        }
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
            } else if (p121 && selected.protocol <= 766 && selected.protocol != 686) {
                const auto converted = ConvertEarlyP121Trade(selected.protocol, body, target, *binding,
                                                              SelectLegacyBlockProjector(selected.protocol));
                if (!converted) { omit(); return; }
                const auto sent = send(packet, std::move(target));
#if MAGICSTAR_MANAGED_RAKNET_LAB
                getSelf().getLogger().info("MagicStar trade protocol={} window={} bytes={} sent={}",
                    selected.protocol, static_cast<unsigned char>(body.front()), body.size(), sent);
#else
                (void)sent;
#endif
                return;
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
            if (embedsItemRegistry && !embeddedBinding) { reject(); return; }
            const P1001BodyPacket outgoing(packet, std::move(target));
            const auto stillLive = [&] {
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
                // SendP944Packet has already checked both subclient IDs.
                return CanInvokeWitnessedP944Send(origin.network, source, selected, true, current);
#else
                return current();
#endif
            };
            if (!stillLive()) return;
            P2168StartGameReservation attempt{{start.mRuntimeId.get().rawID, start.mEntityId.get().rawID}};
            const auto reserved = ReserveP2168StartGame(source, selected, attempt);
            if (reserved == P2168StartGameSend::Rejected) { reject(); return; }
            if (reserved == P2168StartGameSend::Coalesced) return;
            bool publishEmbedded = false;
            const auto delivery = InvokeStartGame([&] {
                if (!stillLive()) return false;
                // Do not put the embedded registry into Sending until the last
                // recipient check passes. Reentrant inventory must then queue.
                if (embeddedBinding) {
                    std::scoped_lock lock(mIngressMutex);
                    auto* record = recordLocked();
                    if (!record) return false;
                    if (!record->p944_inventory.ready()) {
                        if (!record->p944_inventory.beginRegistrySend()) {
                            MarkLatestClosing(*record, selected);
                            return false;
                        }
                        publishEmbedded = true;
                    }
                }
                origin(source, outgoing, subId);
                return true;
            }, [&] { return (!publishEmbedded || publishRegistry(embeddedBinding)) && stillLive(); });
            CompleteP2168StartGame(source, selected, attempt, delivery);
            return;
        }
        if (id == Id::ItemRegistryPacket) {
            if (embedsItemRegistry) {
                // These clients received the list in StartGame; ID 162 was an optional component packet.
                std::vector<detail::P2225ItemRegistryEntryView> entries;
                if (detail::ReadPinnedLegacyRegistry(body, native::Sha256Lowercase, entries) !=
                    ItemRegistryStatus::Converted) reject();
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
                if (id == Id::InventoryContent && binding && (selected.protocol == 712 || selected.protocol == 729)) {
                    packet_adapters::detail::P2225InventoryCursor cursor(body);
                    const auto windowId = cursor.var32();
                    const auto count = cursor.var32();
                    for (std::uint32_t index = 0; index < count && cursor.valid(); ++index) {
                        P2225ItemInstanceNewView item;
                        if (!ReadP2225ItemInstanceNew(cursor, item)) break;
                        if (packet_adapters::detail::WriteP944ItemInstance(item, binding.get())) continue;
                        getSelf().getLogger().info(
                            "MagicStar rejected_content window={} slot={} item={} count={} aux={} block={} mapped={}",
                            windowId, index, item.item_id, item.count, item.metadata, item.block_network_id,
                            binding->TargetId(item.item_id).has_value());
                        break;
                    }
                }
                if (id == Id::InventoryTransaction && (selected.protocol == 712 || selected.protocol == 729)) {
                    namespace tx = packet_adapters::detail;
                    tx::P2225InventoryCursor cursor(body);
                    tx::P2225TransactionHeaderView header;
                    if (tx::ReadTransactionLegacySlots(cursor, header)) {
                        const auto variant = cursor.var32();
                        const auto actions = cursor.var32();
                        tx::P2225TransactionUseView use;
                        const bool parsed = actions == 0 && variant >= 2 && variant <= 4 &&
                            tx::ReadP2225TransactionUse(cursor, variant, use) && cursor.finished();
                        getSelf().getLogger().info(
                            "MagicStar rejected_transaction variant={} actions={} request={} legacy={} parsed={} "
                            "action={} hand={} slot={} item={} count={} block={} runtime_nonzero={}",
                            variant, actions, header.request, header.has_legacy, parsed, use.action, use.hand,
                            use.slot, use.item.item_id, use.item.count, use.block, use.runtime_nonzero);
                    }
                }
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
                        P975CatalogDiagnostics debug_diag;
                        if (selected.protocol == 685) {
                            try {
                                static bool dumped_native = false;
                                if (!dumped_native) {
                                    dumped_native = true;
                                    std::ofstream file(getSelf().getDataDir() / "debug-native52-2225.bin", std::ios::binary);
                                    file.write(pending->body().data(), static_cast<std::streamsize>(pending->body().size()));
                                }
                            } catch (...) {}
                        }
                        status = ConvertP2225CraftingCatalog(pending->body(), *binding, target,
                            SelectLegacyBlockProjector(selected.protocol), &debug_diag, next.get());
                        if (selected.protocol == 685) {
                            getSelf().getLogger().info(
                                "MagicStar crafting685_debug status={} source={} retained={} filtered={} absent_unlock={} potions={} containers={} reducers={} out_bytes={}",
                                static_cast<int>(status), debug_diag.source_recipes, debug_diag.retained_recipes,
                                debug_diag.filtered_recipes, debug_diag.filtered_absent_unlock, debug_diag.filtered_potions,
                                debug_diag.filtered_containers, debug_diag.filtered_reducers, target.size());
                            try {
                                static bool dumped_target = false;
                                if (!dumped_target) {
                                    dumped_target = true;
                                    std::ofstream file(getSelf().getDataDir() / "debug-target52-685.bin", std::ios::binary);
                                    file.write(target.data(), static_cast<std::streamsize>(target.size()));
                                }
                            } catch (...) {}
                        }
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
        if (p121 && selected.protocol < 766 && wireId == 302) {
            if (ConvertPreResinTrimData(body, target, identifiers)) (void)send(packet, std::move(target));
            else omit();
        } else if (is924 && (wireId == 26 || wireId == 36 || wireId == 43 || wireId == 46 || wireId == 56 ||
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
        } else if (p121 && selected.protocol <= 860 && wireId == 29) {
            if (ConvertP2225UpdateAttributesToP121(selected.protocol, body, target) == P2225ActorDataConversionStatus::Converted)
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
