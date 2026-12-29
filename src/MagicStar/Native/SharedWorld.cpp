#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/OwnedBodyPacket.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/Native/VanillaDefinitions.h"
#include "MagicStar/Translation/Session.h"

#include "ll/api/mod/NativeMod.h"
#include "mc/network/BatchedNetworkPeer.h"
#include "mc/network/MinecraftPackets.h"
#include "mc/network/packet/PlayStatusPacket.h"

namespace magicstar {
using namespace translation;

bool MagicStar::loadSharedDefinitions() {
    mWorldDefinitions = native::loadDefinitions(getSelf().getConfigDir(), getSelf().getModDir());
    if (!mWorldDefinitions) {
        getSelf().getLogger().error("MagicStar missing or mismatched vanilla world or item definitions");
        return false;
    }
    if (mWorldDefinitions->items.empty())
        getSelf().getLogger().warn("MagicStar legacy-item-components.bin missing, no separate item components for protocols 685-766");
    getSelf().getLogger().info("MagicStar shared world enabled host={}", ProtocolRegistry::kCanonicalProtocol);
    return true;
}

std::shared_ptr<Session> MagicStar::prepareSharedWorld(int protocol) {
    const Route route{ProtocolRegistry::kCanonicalProtocol, protocol};
    // Keep the dedicated NetherNet presentation and experimental 1.20 lanes.
    // Their admission, native offhand operations and loading controls are coupled.
    if (!route.known() || route.native() || protocol == 2259) return {};
    return Session::afterLogin(route, mWorldDefinitions, native::Sha256Lowercase, mTranslationCache);
}

NetworkPeer::DataStatus MagicStar::receiveSharedWorld(LatestConnectionSelection const& selected,
    std::shared_ptr<Session> const& world, std::string& bytes) {
    using Status = NetworkPeer::DataStatus;
    const auto frame = Frame::primary(bytes);
    if (!frame) return Status::BrokenData;
    const auto id = frame->id;
    {
        std::scoped_lock lock(mIngressMutex);
        auto* record = FindLatestLoginRecord(selected, LatestLoginState::Forwarded);
        if (!record || record->sharedWorld != world) return Status::NoData;
        switch (id) {
        case 4: case 5: case 8: case 69: case 84: case 115: case 129: case 156: case 323: case 340:
            break;
        default:
            if (!record->startGameForwarded || !record->authenticated_player ||
                record->authenticated_player->runtime_id != record->startGameRuntimeId ||
                !mSessions.isAuthenticated(record->identity.ownerKey, record->identity.connectionToken, record->protocol))
                return Status::NoData;
        }
    }
    const auto action = world->receive(bytes);
    if (action == Action::Omit) return Status::NoData;
    if (action == Action::Reply) {
        if (IsLatestLoginCurrent(selected, LatestLoginState::Forwarded))
            selected.peer->sendPacket(bytes, NetworkPeer::Reliability::ReliableOrdered, Compressibility::Compressible);
        return Status::NoData;
    }
    if (action != Action::Pass && action != Action::Replace) {
        if (world->fail()) {
            getSelf().getLogger().warn("MagicStar rejected inbound client={} packet={}", selected.protocol, id);
            RejectLatestIngressSelection(selected);
        }
        return Status::BrokenData;
    }
    std::scoped_lock lock(mIngressMutex);
    auto* record = FindLatestLoginRecord(selected, LatestLoginState::Forwarded);
    if (!record || record->sharedWorld != world) return Status::NoData;
    if (packet_adapters::NeedsLegacyInitialLoadingEnd(selected.protocol)) {
        if (id == 113) {
            if (record->spawnForwarded) record->initialLoading.confirmSpawnInitialization();
            else record->initialLoading.confirmInitialization();
        }
        if (id == 45) record->initialLoading.confirmRespawn();
    }
    return Status::HasData;
}

bool MagicStar::sendSharedWorld(NetworkIdentifier const& source, Packet const& packet, SubClientId recipient,
                               LatestConnectionSelection const& selected, native::PacketSend const& origin) {
    std::shared_ptr<Session> world;
    {
        std::scoped_lock lock(mIngressMutex);
        auto* record = mIngressConnections.findUnique(selected);
        if (!record || !record->sharedWorld) return false;
        if (recipient != SubClientId::PrimaryClient || packet.mSenderSubId != SubClientId::PrimaryClient ||
            FindLatestLoginRecord(selected, LatestLoginState::Forwarded) != record) return true;
        world = record->sharedWorld;
    }
    const auto id = static_cast<std::uint32_t>(packet.getId());
    const auto reject = [&] {
        if (world->fail()) {
            getSelf().getLogger().warn("MagicStar rejected outbound client={} packet={}", selected.protocol, id);
            RejectLatestIngressSelection(selected);
        }
        return true;
    };
    try {
        const auto current = [&] {
            return IsLatestConnectionCurrent(source, selected) &&
                   SameIngressPeer(native::CurrentBatchedPeer(origin.network, source), selected.peer);
        };
        // #11 can be deferred until #162 on older clients. Construct each
        // different packet's own native header instead of changing its body ID.
        const auto send = [&](std::string& bytes) {
            auto frame = Frame::primary(bytes);
            if (!frame) return false;
            auto header = id == frame->id ? std::shared_ptr<Packet>{}
                : MinecraftPackets::createPacket(static_cast<MinecraftPacketIds>(frame->id));
            if (id != frame->id && !header) return false;
            // The publication owns this frame and sends it exactly once.
            bytes.erase(0, bytes.size() - frame->body.size());
            native::OwnedBodyPacket projected(header ? *header : packet, std::move(bytes));
            return current() && origin.sendCurrent(*this, source, projected, recipient, selected);
        };
        BinaryStream stream;
        packet.write(stream);
        auto publication = world->prepare({id, stream.mBuffer});
        if (publication.packet.action == Action::Omit) return true;
        if (publication.packet.action != Action::Pass && publication.packet.action != Action::Replace) return reject();
        if (publication.player.runtime) {
            std::scoped_lock lock(mIngressMutex);
            auto* record = FindLatestLoginRecord(selected, LatestLoginState::Forwarded);
            if (!record || record->sharedWorld != world) return true;
            if (record->authenticated_player && record->authenticated_player->runtime_id != publication.player.runtime)
                publication.packet.action = Action::Unsupported;
        }
        if (publication.packet.action == Action::Unsupported) return reject();
        for (auto& prefix : publication.before) if (!send(prefix)) return reject();
        if (publication.packet.action == Action::Pass) {
            if (!current() || !origin.sendCurrent(*this, source, packet, recipient, selected)) return reject();
        } else if (!send(publication.packet.bytes)) return reject();
        if (packet.getId() != MinecraftPacketIds::PlayStatus && !publication.needsCommit(id)) return true;
        if (!current()) return true;
        std::scoped_lock lock(mIngressMutex);
        auto* record = FindLatestLoginRecord(selected, LatestLoginState::Forwarded);
        if (!record || record->sharedWorld != world) return true;
        if (publication.player.runtime) {
            record->startGameForwarded = true;
            record->startGameRuntimeId = publication.player.runtime;
        }
        if (packet.getId() == MinecraftPacketIds::PlayStatus &&
            static_cast<const PlayStatusPacket&>(packet).mStatus == PlayStatus::PlayerSpawn)
            record->spawnForwarded = true;
        world->sent(id, publication);
    } catch (...) {
        return reject();
    }
    return true;
}
} // namespace magicstar
