#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/OwnedBodyPacket.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/Translation/Session.h"

#include "ll/api/mod/NativeMod.h"
#include "mc/network/BatchedNetworkPeer.h"
#include "mc/network/MinecraftPackets.h"
#include "mc/network/packet/PlayStatusPacket.h"

namespace magicstar {
using namespace translation;

bool MagicStar::sendSharedWorld(NetworkIdentifier const& source, Packet const& packet, SubClientId recipient,
                               LatestConnectionSelection const& selected, native::PacketSend const& origin) {
    std::shared_ptr<Session> world;
    {
        std::scoped_lock lock(mIngressMutex);
        auto* record = mIngressConnections.findUnique(selected);
        // Only admission owns PlayStatus before the session is installed.
        // A stale generation must never fall through to the reference sender.
        if (!record) return true;
        if (!record->sharedWorld) return packet.getId() != MinecraftPacketIds::PlayStatus;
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
