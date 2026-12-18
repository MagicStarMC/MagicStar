#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/LegacyPacketObservation.h"
#include "MagicStar/Native/OwnedBodyPacket.h"
#include "MagicStar/Native/P2225CompatibilityChecks.h"
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/PacketAdapters/P2259/P2259ActorBlocks.h"
#include "MagicStar/PacketAdapters/P2259/P2259BlockItems.h"
#include "MagicStar/PacketAdapters/P2259/P2259CreativeBlocks.h"
#include "MagicStar/PacketAdapters/P2259/P2259Routes.h"
#include "MagicStar/PacketAdapters/P2259/P2259Terrain.h"
#include "MagicStar/PacketAdapters/P2259/P2259World.h"
#include "MagicStar/Runtime/P2259RecipeDelivery.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/Bedrock.h"
#include "mc/network/MinecraftPackets.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/NetworkIdentifier.h"
#include "mc/network/NetworkSystem.h"
#include "mc/network/packet/AddActorPacket.h"
#include "mc/network/packet/RemoveActorPacket.h"
#include "mc/network/packet/SetActorDataPacket.h"
#include "mc/network/packet/StartGamePacket.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/block/definition/ServerBlockProperty.h"
#include "mc/world/level/storage/LevelData.h"

#if MAGICSTAR_MANAGED_RAKNET_LAB
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/deps/core/utility/ReadOnlyBinaryStream.h"
#include "mc/network/packet/ItemStackRequestPacket.h"
#include "mc/network/packet/PlayerAuthInputPacket.h"
#include "mc/world/containers/ContainerEnumName.h"
#include "mc/world/inventory/network/ItemStackRequestAction.h"
#include "mc/world/inventory/network/ItemStackRequestData.h"
#endif

#include <mutex>

namespace magicstar {
namespace {
using namespace packet_adapters;
using Id = MinecraftPacketIds;
using preview_wire::WireModel;

#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
constexpr bool kMixedNativeLanes = true;
#else
constexpr bool kMixedNativeLanes = false;
#endif

enum class P2259SendResult { NotInvoked, NativeOriginReturned };

[[nodiscard]] bool NativeP2259PeerCurrent(
    NetworkSystem& network, NetworkIdentifier const& source,
    LatestConnectionSelection const& selected
) noexcept {
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
    if (selected.protocol != 2259 || selected.sequence == 0 || !selected.peer ||
        source.mType != NetworkIdentifier::Type::NetherNet) return false;
    try {
        if (!source.mNetherNetId.isValid()) return false;
        // Never nest the native lock with the ingress lock or cross a send.
        return SameIngressPeer(native::CurrentBatchedPeer(network, source), selected.peer);
    } catch (...) {
        return false;
    }
#else
    (void)network;
    (void)source;
    (void)selected;
    return true;
#endif
}

bool ProjectSettings(std::string_view body, std::string& output) {
    return preview_startup::ProjectNetworkSettings(body, WireModel::P2225, WireModel::P2259, output) ==
           preview_startup::ProjectionStatus::Converted;
}

#if MAGICSTAR_MANAGED_RAKNET_LAB
static_assert(static_cast<int>(ItemStackRequestActionType::CraftDiscPress) == 18);
static_assert(static_cast<int>(ContainerEnumName::DiscPressBlockContainer) == 67);
static_assert(static_cast<int>(ContainerEnumName::DiscPressDyeContainer) == 68);
static_assert(static_cast<int>(ContainerEnumName::DiscPressDiscContainer) == 69);
static_assert(static_cast<int>(ContainerEnumName::DiscPressResultPreviewContainer) == 70);

// The standalone and embedded forms use different native action representations.
// Exercise both readers without dispatching anything to a player or a world.
bool VerifyDiscPressRequests() {
    std::string request{5, 5, 16, 18, 10};
    request += "record.cat";
    request.push_back(2);
    for (char container = 67; container <= 70; ++container)
        request.append({3, 3, 1, container, 0, 0, 1, 0, 0, 0, 0});
    request.append(5, '\0');
    auto const verify = [](Id id, std::string const& body) {
        auto packet = MinecraftPackets::createPacket(id);
        ReadOnlyBinaryStream input(std::string_view(body), false);
        if (!packet || packet->getId() != id || !packet->_read(input) || input.mHasOverflowed ||
            input.mReadPointer != body.size()) return false;
        BinaryStream written;
        packet->write(written);
        if (written.mBuffer != body) return false;
        if (id == Id::ItemStackRequest) {
            auto const& batch = static_cast<ItemStackRequestPacket const&>(*packet).mRequests.get();
            if (batch.size() != 1 || batch.front().mClientRequestId.get().mRawId != -3) return false;
            auto const& actions = batch.front().mActions.get();
            if (actions.size() != 5) return false;
            auto const* press = std::get_if<ItemStackRequestCereal::CraftDiscPressActionData>(&actions.front());
            return press && press->mTrackSoundEventId.get() == "record.cat" && press->mNumCrafts == 2;
        }
        auto const& stack = static_cast<PlayerAuthInputPacket const&>(*packet).mItemStackRequest.get();
        if (!stack || stack->mClientRequestId.get().mRawId != -3) return false;
        auto const& actions = stack->mActions.get();
        return actions.size() == 5 && actions.front() &&
               actions.front()->mActionType == ItemStackRequestActionType::CraftDiscPress;
    };
    std::string movement(32, '\0');
    movement.append({3, 56, 72, 124, 3, 0, 0});
    movement.append(8, '\0');
    movement.push_back(42);
    movement.append(12, '\0');
    movement.append({0, 1});
    movement += request;
    movement.append(31, '\0');
    const auto batch = verify(Id::ItemStackRequest, '\1' + request);
    const auto embedded = verify(Id::PlayerAuthInputPacket, movement);
    MagicStar::getInstance().getSelf().getLogger().info(
        "MagicStar disc_press native_batch={} native_embedded={}", batch, embedded);
    return batch && embedded;
}
#endif

bool ProjectWorld(const StartGamePacket& start, std::string_view body, std::string& output) {
    detail::StartGameSnapshot snapshot;
    return p2259::ProjectWorld(body, snapshot, output, native::Sha256Lowercase) &&
        snapshot.hashes == static_cast<bool>(start.mBlockNetworkIdsAreHashes) &&
        snapshot.client_generation == static_cast<bool>(start.mServerEnabledClientSideGeneration) &&
        snapshot.checksum == static_cast<std::uint64_t>(start.mServerBlockTypeRegistryChecksum) &&
        start.mBlockProperties.get().size() == 98 && snapshot.entity_runtime_id &&
        snapshot.entity_runtime_id == start.mRuntimeId.get().rawID && snapshot.entity_unique_id == start.mEntityId.get().rawID;
}
} // namespace

bool native::validateP2225ToP2259Startup() {
    try {
        const auto level = ll::service::getLevel();
        if (!level || level->getLevelData().getBaseGameVersion().mSemVersion->asString() != "*") return false;
#if MAGICSTAR_MANAGED_RAKNET_LAB
        if (!VerifyDiscPressRequests()) return false;
#endif
        auto settings = MinecraftPackets::createPacket(Id::NetworkSettings);
        auto packet = MinecraftPackets::createPacket(Id::StartGame);
        if (!settings || settings->getId() != Id::NetworkSettings || !packet || packet->getId() != Id::StartGame)
            return false;
        BinaryStream negotiation;
        settings->write(negotiation);
        std::string output;
        if (!ProjectSettings(negotiation.mBuffer, output) || output != negotiation.mBuffer + '\0') return false;
        auto& start = static_cast<StartGamePacket&>(*packet);
        auto& version = start.mSettings->mBaseGameVersion.get();
        version.mSemVersion->mValidVersion = true;
        version.mSemVersion->mAnyVersion = true;
        version.mNeverCompatible = false;
        start.mBlockNetworkIdsAreHashes = true;
        start.mServerEnabledClientSideGeneration = false;
        start.mRuntimeId->rawID = 42;
        BinaryStream world;
        start.write(world);
        // The packet factory has no live world definitions. Validate its envelope
        // and the pinned target compounds independently before accepting clients.
        detail::StartGameCursor blocks(p2259::BlockDefinitions());
        if (blocks.var32() != 125) return false;
        for (const auto& row : p2259::definitions::rows) {
            if (blocks.readString() != row.name || !detail::ReadNetworkNbtCompound(blocks)) return false;
        }
        preview_startup::StartGameJoinLayout layout;
        return blocks.finished() && preview_backend::ProjectPacket(
            {PacketDirection::ServerToClient, {2225, 2259}, 11}, world.mBuffer, output) &&
            preview_startup::InspectStartGame(output, WireModel::P2259, layout) == preview_startup::StartGameReadStatus::Read;
    } catch (...) { return false; }
}

void MagicStar::SendP2259Packet(NetworkIdentifier const& source, Packet const& packet, SubClientId subId,
                               LatestConnectionSelection const& selected, native::PacketSend const& origin) {
    if (subId != SubClientId::PrimaryClient || packet.mSenderSubId != SubClientId::PrimaryClient || isStopping()) return;
    const auto id = packet.getId();
    const auto wire = static_cast<std::uint32_t>(id);
    const bool control = id == Id::PlayStatus || id == Id::Disconnect;
    const bool settings = id == Id::NetworkSettings;
    if (!control && selected.disposition != (settings ? LatestStartGameDisposition::Negotiating :
                                                       LatestStartGameDisposition::Convert)) return;
    const auto current = [&] {
        return control || settings ? IsLatestConnectionCurrent(source, selected) :
                                     IsCurrentLegacyWorldSelection(source, selected);
    };
    const auto experimentalCurrent = [&]() noexcept {
        try { return current(); } catch (...) { return false; }
    };
    const auto nativePeerCurrent = [&]() noexcept {
        return NativeP2259PeerCurrent(origin.network, source, selected);
    };
    const auto send = [&](Packet const& outgoing) {
        if (!experimentalCurrent() || !nativePeerCurrent()) return P2259SendResult::NotInvoked;
        // The native send receives the original identity and performs its own lookup.
        // Returning normally is not an acknowledgement of delivery.
        origin(source, outgoing, subId);
        return P2259SendResult::NativeOriginReturned;
    };
    const auto cancelOwnStartGame = [&](P2168StartGameIdentity player) noexcept {
        try {
            std::scoped_lock lock(mIngressMutex);
            if (auto* record = mIngressConnections.findExact(selected);
                record && record->pending_start_game && record->pending_start_game->player == player) {
                record->pending_start_game.reset();
            }
        } catch (...) {
        }
    };
    const auto reject = [&] {
        if (control) return;
        if constexpr (kMixedNativeLanes) {
            if (!nativePeerCurrent()) return;
        }
        rejectLatestStartGame(source, subId, selected);
    };
    try {
        if constexpr (kMixedNativeLanes) {
            if (!experimentalCurrent()) return;
        } else {
            if (!current()) return;
        }
        if (id == Id::CraftingData || id == Id::UnlockedRecipes) {
            const auto withCurrent = [&](auto transition) {
                std::scoped_lock lock(mIngressMutex);
                auto* record = FindLegacyWorldRecord(selected.connection_identity, selected);
                return record && transition(record->p2168_p2259_recipes);
            };
            try {
                BinaryStream stream;
                packet.write(stream);
                const auto traffic = id == Id::CraftingData ? RecipeTraffic::Directory : RecipeTraffic::Unlocks;
                if (DispatchP2259Recipes(selected.sequence, traffic,
                        std::make_shared<const native::OwnedBodyPacket>(packet, std::move(stream.mBuffer)),
                        withCurrent, [&](const auto& projected) {
                            if (send(projected) != P2259SendResult::NativeOriginReturned || !nativePeerCurrent())
                                return false;
                            if (InventoryObservationEnabled()) {
                                static native::LegacyPacketObservation submitted;
                                submitted.note(getSelf(), 2259, static_cast<std::uint32_t>(projected.getId()),
                                               "recipe_submitted");
                            }
                            return true;
                        })) return;
            } catch (...) {
                // The native call may already have run. Never replay that directory.
            }
            {
                std::scoped_lock lock(mIngressMutex);
                if (auto* record = mIngressConnections.findExact(selected)) record->p2168_p2259_recipes.close();
            }
            static native::LegacyPacketObservation failedRecipe;
            failedRecipe.note(getSelf(), 2259, wire, "recipe_delivery_stopped");
            return;
        }
        if (p2259::SharedServerPacket(wire)) {
            if (id == Id::RemoveActor) {
                RemoveDisplayMinecart(selected, static_cast<const RemoveActorPacket&>(packet).mEntityId.get().rawID);
            } else if (id == Id::ChangeDimension) {
                ClearDisplayMinecarts(selected);
            }
            if constexpr (kMixedNativeLanes) (void)send(packet);
            else origin(source, packet, subId);
            return;
        }
        const AdapterKey key{PacketDirection::ServerToClient, {2225, 2259}, wire};
        const bool terrain = wire == 21 || wire == 58 || wire == 110 || wire == 172 || wire == 174;
        const bool blockItems = p2259::HandlesBlockItems(wire);
        const bool actors = p2259::HandlesActorBlocks(wire);
        if (!settings && !terrain && !blockItems && !actors && wire != 145 &&
            preview_backend::ClassifyPacket(key) != preview_backend::PacketRoute::ModeledBody) return;
        BinaryStream stream;
        packet.write(stream);
        std::string target;
        if (id == Id::StartGame) {
            const auto& start = static_cast<const StartGamePacket&>(packet);
            if (!ProjectWorld(start, stream.mBuffer, target)) {
                static native::LegacyPacketObservation worldFailure;
                worldFailure.note(getSelf(), 2259, wire, "unsupported_world");
                reject();
                return;
            }
            const P2168StartGameIdentity player{start.mRuntimeId.get().rawID, start.mEntityId.get().rawID};
            if constexpr (kMixedNativeLanes) {
                const native::OwnedBodyPacket outgoing(packet, std::move(target));
                // Reserve can reject by queuing a close. Do not reserve for an
                // already-stale native witness, even if the ledger still looks current.
                if (!nativePeerCurrent()) return;
                const auto reserved = ReserveP2168StartGame(source, selected, player);
                if (reserved == P2168StartGameSend::Rejected) { reject(); return; }
                if (reserved == P2168StartGameSend::Coalesced) return;
                try {
                    if (send(outgoing) == P2259SendResult::NativeOriginReturned && nativePeerCurrent()) {
                        // Completes only the exact, still-unique active ingress generation.
                        CompleteP2168StartGame(source, selected, player);
                    } else {
                        cancelOwnStartGame(player);
                    }
                } catch (...) {
                    // A throwing native call is neither a skip nor successful return.
                    cancelOwnStartGame(player);
                    reject();
                }
            } else {
                const auto reserved = ReserveP2168StartGame(source, selected, player);
                if (reserved == P2168StartGameSend::Rejected) { reject(); return; }
                if (reserved == P2168StartGameSend::Coalesced || !current()) return;
                origin(source, native::OwnedBodyPacket(packet, std::move(target)), subId);
                CompleteP2168StartGame(source, selected, player);
            }
            return;
        }
        MinecartIdentities::Identity display;
        if (id == Id::SetActorData)
            display = CaptureDisplayMinecart(selected, static_cast<const SetActorDataPacket&>(packet));
        const bool converted = settings ? ProjectSettings(stream.mBuffer, target) :
            terrain ? p2259::ProjectTerrain(wire, stream.mBuffer, target) :
            blockItems ? p2259::ProjectBlockItems(wire, stream.mBuffer, target, selected.recipientRuntimeId) :
            actors ? p2259::ProjectActorBlocks(wire, stream.mBuffer, target, display ? &display->display : nullptr) :
            wire == 145 ? p2259::ProjectCreativeBlocks(stream.mBuffer, target) :
            static_cast<bool>(preview_backend::ProjectPacket(key, stream.mBuffer, target));
        if (!converted) {
            static native::LegacyPacketObservation observation;
            observation.note(getSelf(), 2259, wire, "projection_failed");
            if (settings || terrain || wire == 7 || wire == 30 || wire == 49 || wire == 50 || wire == 148) reject();
            return;
        }
        if (id == Id::AddActor) {
            const auto& spawn = static_cast<const AddActorPacket&>(packet);
            if (!PublishDisplayActor(selected, spawn.mEntityId.get().rawID,
                                     spawn.mRuntimeId.get().rawID, spawn.mActorType.get())) return;
        }
        if (display && !IsDisplayMinecartCurrent(selected, display)) return;
        if constexpr (kMixedNativeLanes) {
            (void)send(native::OwnedBodyPacket(packet, std::move(target)));
        } else {
            if (current()) origin(source, native::OwnedBodyPacket(packet, std::move(target)), subId);
        }
    } catch (...) { reject(); }
}

} // namespace magicstar
#endif
