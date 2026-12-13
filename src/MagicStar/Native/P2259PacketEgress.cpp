#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/LegacyPacketObservation.h"
#include "MagicStar/Native/OwnedBodyPacket.h"
#include "MagicStar/Native/P2225CompatibilityChecks.h"
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/PacketAdapters/P2259/P2259Routes.h"
#include "MagicStar/PacketAdapters/P2259/P2259Terrain.h"
#include "MagicStar/PacketAdapters/P2259/P2259World.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/Bedrock.h"
#include "mc/network/MinecraftPackets.h"
#include "mc/network/packet/StartGamePacket.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/block/definition/ServerBlockProperty.h"
#include "mc/world/level/storage/LevelData.h"

namespace magicstar {
namespace {
using namespace packet_adapters;
using Id = MinecraftPacketIds;
using preview_wire::WireModel;

bool ProjectSettings(std::string_view body, std::string& output) {
    return preview_startup::ProjectNetworkSettings(body, WireModel::P2225, WireModel::P2259, output) ==
           preview_startup::ProjectionStatus::Converted;
}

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
    const auto reject = [&] {
        if (!control) rejectLatestStartGame(source, subId, selected);
    };
    try {
        if (!current()) return;
        if (p2259::SharedServerPacket(wire)) {
            origin(source, packet, subId);
            return;
        }
        const AdapterKey key{PacketDirection::ServerToClient, {2225, 2259}, wire};
        const bool terrain = wire == 21 || wire == 58 || wire == 110 || wire == 172 || wire == 174;
        if (!settings && !terrain && preview_backend::ClassifyPacket(key) != preview_backend::PacketRoute::ModeledBody) return;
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
            const auto reserved = ReserveP2168StartGame(source, selected, player);
            if (reserved == P2168StartGameSend::Rejected) { reject(); return; }
            if (reserved == P2168StartGameSend::Coalesced || !current()) return;
            origin(source, native::OwnedBodyPacket(packet, std::move(target)), subId);
            CompleteP2168StartGame(source, selected, player);
            return;
        }
        const bool converted = settings ? ProjectSettings(stream.mBuffer, target) :
            terrain ? p2259::ProjectTerrain(wire, stream.mBuffer, target) :
            static_cast<bool>(preview_backend::ProjectPacket(key, stream.mBuffer, target));
        if (!converted) {
            static native::LegacyPacketObservation observation;
            observation.note(getSelf(), 2259, wire, "projection_failed");
            if (settings || terrain || wire == 7 || wire == 30 || wire == 49 || wire == 50 || wire == 148) reject();
            return;
        }
        if (current()) origin(source, native::OwnedBodyPacket(packet, std::move(target)), subId);
    } catch (...) { reject(); }
}

} // namespace magicstar
#endif
