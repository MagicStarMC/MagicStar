#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/MagicStar.h"
#include "MagicStar/Native/BroadcastTerrainSource.h"
#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/Native/PacketEgress.h"
#include "MagicStar/Native/PacketSend.h"
#include "mc/network/ClientNetworkSystem.h"
#include "mc/network/LoopbackPacketSender.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/NetworkIdentifier.h"
#include "mc/network/NetworkIdentifierWithSubId.h"
#include "mc/network/Packet.h"
#include "mc/network/ServerNetworkSystem.h"

#include <cstddef>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace magicstar {
namespace {

// These projections depend only on this broadcast's body and a fixed target
// block table. Packet headers and admission remain per recipient.
class BroadcastTerrainBodies {
public:
    explicit BroadcastTerrainBodies(MinecraftPacketIds id)
        : enabled_(id == MinecraftPacketIds::UpdateBlock ||
                   id == MinecraftPacketIds::UpdateBlockSynced ||
                   id == MinecraftPacketIds::UpdateSubChunkBlocks ||
                   id == MinecraftPacketIds::FullChunkData ||
                   id == MinecraftPacketIds::SubChunkPacket) {}

    void Observe(const LatestConnectionSelection& selection) {
        if (auto* target = FindCandidate(selection)) ++target->candidate_count;
    }

    native::BroadcastTerrainReuse Reuse(const LatestConnectionSelection& selection) {
        auto* target = FindCandidate(selection);
        if (!target) return {};
        const bool mixed = p2168_.candidate_count != 0 && p2193_.candidate_count != 0;
        return {target->protocol, target->candidate_count > 1 ? &target->body : nullptr,
                mixed ? &source_ : nullptr};
    }

private:
    struct Projection {
        native::TerrainProjectionTarget protocol;
        std::size_t candidate_count = 0;
        std::shared_ptr<const std::string> body{};
    };

    Projection* FindCandidate(const LatestConnectionSelection& selection) {
        if (!enabled_) return nullptr;
        if (selection.protocol == 2168 && selection.disposition == LatestStartGameDisposition::Convert)
            return &p2168_;
        if (selection.protocol == 2193 && selection.disposition == LatestStartGameDisposition::Joining)
            return &p2193_;
        return nullptr;
    }

    const bool enabled_;
    Projection p2168_{native::TerrainProjectionTarget::P2168};
    Projection p2193_{native::TerrainProjectionTarget::P2193};
    native::BroadcastTerrainSource source_;
};

} // namespace

void native::sendBroadcast(
    LoopbackPacketSender& sender,
    std::vector<NetworkIdentifierWithSubId> const& recipients,
    Packet const& packet,
    BroadcastOrigin const& origin,
    SingleSend sendOriginal
) {
    auto& plugin = MagicStar::getInstance();
    auto callback = plugin.enterNativeCallback();
    if (!callback && !plugin.isStopping()) {
        (sender.*origin)(recipients, packet);
        return;
    }
    auto id = packet.getId();
    bool legacyCovered = id == MinecraftPacketIds::PlayerList ||
                         id == MinecraftPacketIds::SetActorData ||
                         id == MinecraftPacketIds::AddActor ||
                         id == MinecraftPacketIds::MoveDeltaActor ||
                         id == MinecraftPacketIds::PlayerEquipment ||
                         id == MinecraftPacketIds::Animate ||
                         id == MinecraftPacketIds::PlaySound ||
                         id == MinecraftPacketIds::ClientboundUpdateSoundData ||
                         id == MinecraftPacketIds::RecordStarted ||
                         id == MinecraftPacketIds::NetworkSettings;
    struct Target {
        NetworkIdentifier id;
        SubClientId subId;
        LatestConnectionSelection selection;
    };
    std::vector<Target> targets;
    BroadcastTerrainBodies terrainBodies(id);
    // A recipient can bind a 2193 route while a mixed broadcast is collected.
    // Use the captured generation at the final native send in this mode.
    bool split = plugin.IsLatestLoginProtocolReady(2193);
    // Readiness can be revoked during collection, after a recipient changed
    // generation. Keep the original-send checks for this whole broadcast.
    const bool revalidateOriginal = plugin.IsLatestLoginProtocolReady(2168) ||
                                    plugin.IsLatestLoginProtocolReady(1001);
    try {
        targets.reserve(recipients.size());
        for (auto const& recipient : recipients) {
            auto& target = targets.emplace_back(recipient.id, recipient.subClientId, LatestConnectionSelection{});
            if (!native::matchesOutboundIdentifierSnapshot(recipient.id, target.id)) return;
            target.selection = plugin.SelectLatestConnection(target.id);
            auto const& selection = target.selection;
            if (selection.disposition != LatestStartGameDisposition::PassOriginal
                && (selection.protocol != 1001 || legacyCovered
                    || selection.disposition != LatestStartGameDisposition::Convert)) { split = true; }
            terrainBodies.Observe(selection);
        }
    } catch (...) { return; }
    if (!split && (!revalidateOriginal || targets.empty())) {
        (sender.*origin)(recipients, packet);
        return;
    }
    auto& network = std::visit(
        [](auto const& reference) -> NetworkSystem& { return reference.get(); },
        static_cast<ClientOrServerNetworkSystemRef::BaseT&>(sender.mNetwork.get())
    );
    const PacketSend send{network, sendOriginal};
    for (auto const& target : targets) {
        if (split) {
            DispatchLatestSend(plugin, target.id, packet, target.subId, target.selection,
                send, terrainBodies.Reuse(target.selection));
        } else if (plugin.IsLatestConnectionCurrent(target.id, target.selection)) {
            send(target.id, packet, target.subId);
        }
    }
}
} // namespace magicstar
#endif
