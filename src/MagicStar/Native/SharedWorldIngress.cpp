#include "MagicStar/MagicStar.h"

#include "MagicStar/Translation/Session.h"

#include "ll/api/mod/NativeMod.h"
#include "mc/network/BatchedNetworkPeer.h"

namespace magicstar {
using namespace translation;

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
} // namespace magicstar
