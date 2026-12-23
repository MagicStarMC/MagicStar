#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/MagicStar.h"
#include "MagicStar/Native/BroadcastTerrainSource.h"
#include "MagicStar/Native/MixedBlockSubmission.h"
#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/Native/PacketEgress.h"
#include "MagicStar/Native/PacketSend.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/network/ClientNetworkSystem.h"
#include "mc/network/LoopbackPacketSender.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/NetworkIdentifier.h"
#include "mc/network/NetworkIdentifierWithSubId.h"
#include "mc/network/Packet.h"
#include "mc/network/ServerNetworkSystem.h"

#include <atomic>
#include <cstddef>
#include <memory>
#include <optional>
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

    [[nodiscard]] bool HasSinglePair() const noexcept {
        return p2168_.candidate_count == 1 && p2193_.candidate_count == 1;
    }

    native::BroadcastTerrainReuse Reuse(
        const LatestConnectionSelection& selection, native::MixedBlockSubmission* submission
    ) {
        auto* target = FindCandidate(selection);
        if (!target) return {};
        const bool mixed = p2168_.candidate_count != 0 && p2193_.candidate_count != 0;
        return {target->protocol, target->candidate_count > 1 ? &target->body : nullptr,
                mixed ? &source_ : nullptr, submission};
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
    struct Target {
        NetworkIdentifier id;
        SubClientId subId;
        LatestConnectionSelection selection;
        NativeBroadcastPeer<BatchedNetworkPeer> originalRecipient{};
    };
    auto& network = std::visit(
        [](auto const& reference) -> NetworkSystem& { return reference.get(); },
        static_cast<ClientOrServerNetworkSystemRef::BaseT&>(sender.mNetwork.get())
    );
    std::vector<Target> targets;
    BroadcastTerrainBodies terrainBodies(id);
    // A recipient can bind a 2193 route while a mixed broadcast is collected.
    // Use the captured generation at the final native send in this mode.
    bool split = plugin.IsLatestLoginProtocolReady(2193);
    // Readiness can be revoked during collection, after a recipient changed
    // generation. Keep the original-send checks for this whole broadcast.
    bool revalidateOriginal = std::ranges::any_of(kP120Protocols, [&](int p) { return plugin.IsLatestLoginProtocolReady(p); }) || plugin.IsLatestLoginProtocolReady(2259) || plugin.IsLatestLoginProtocolReady(2168) ||
                                    plugin.IsLatestLoginProtocolReady(975) || plugin.IsLatestLoginProtocolReady(944) ||
                                    plugin.IsLatestLoginProtocolReady(924) ||
                                    plugin.IsLatestLoginProtocolReady(1001);
    for (const auto protocol : packet_adapters::kP121SupportedProtocols) {
        if (revalidateOriginal) break;
        revalidateOriginal = plugin.IsLatestLoginProtocolReady(protocol);
    }
    try {
        targets.reserve(recipients.size());
        for (auto const& recipient : recipients) {
            auto& target = targets.emplace_back(recipient.id, recipient.subClientId, LatestConnectionSelection{});
            if (!native::matchesOutboundIdentifierSnapshot(recipient.id, target.id)) return;
            target.selection = plugin.SelectLatestConnection(target.id);
            auto const& selection = target.selection;
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
            if (selection.disposition == LatestStartGameDisposition::PassOriginal &&
                (target.id.mType == NetworkIdentifier::Type::RakNet ||
                 target.id.mType == NetworkIdentifier::Type::NetherNet)) {
                // Never fall back to the full input list after skipping a stale recipient.
                split = true;
                target.originalRecipient = plugin.CaptureNativeBroadcast(CurrentBatchedPeer(network, target.id), selection);
                if (!target.originalRecipient.peer) {
                    targets.pop_back();
                    continue;
                }
            }
#endif
            // Only the single-send dispatcher owns the per-version packet policy.
            // A native-only audience may still be receiving a legacy UWP player.
            if (selection.disposition != LatestStartGameDisposition::PassOriginal ||
                (selection.sequence && (id == MinecraftPacketIds::AddPlayer || id == MinecraftPacketIds::PlayerList)))
                split = true;
            terrainBodies.Observe(selection);
        }
    } catch (...) { return; }
    if (!split && (!revalidateOriginal || targets.empty())) {
        (sender.*origin)(recipients, packet);
        return;
    }
    static std::atomic<unsigned> mixedBlockReceipts{0};
    constexpr unsigned receiptLimit = 256;
    std::optional<MixedBlockSubmission> submission;
    if (id == MinecraftPacketIds::UpdateBlock && packet.mSenderSubId == SubClientId::PrimaryClient &&
        terrainBodies.HasSinglePair() && plugin.MixedBlockObservationEnabled() &&
        mixedBlockReceipts.load(std::memory_order_relaxed) < receiptLimit) {
        submission.emplace();
    }
    for (auto const& target : targets) {
        const PacketSend send{network, sendOriginal, target.originalRecipient};
        if (split) {
            auto* observe = submission && target.subId == SubClientId::PrimaryClient ? &*submission : nullptr;
            DispatchLatestSend(plugin, target.id, packet, target.subId, target.selection,
                send, terrainBodies.Reuse(target.selection, observe));
        } else if (plugin.IsLatestConnectionCurrent(target.id, target.selection)) {
            send(target.id, packet, target.subId);
        }
    }
    if (!submission || !submission->complete()) return;
    try {
        const auto& p2168 = submission->p2168;
        const auto& p2193 = submission->p2193;
        // A later native send can reenter and close an earlier recipient.
        for (const auto& target : targets) {
            if ((target.selection.sequence == p2168.sequence || target.selection.sequence == p2193.sequence) &&
                !plugin.IsLatestConnectionCurrent(target.id, target.selection)) return;
        }
        auto count = mixedBlockReceipts.load(std::memory_order_relaxed);
        do {
            if (count >= receiptLimit) return;
        } while (!mixedBlockReceipts.compare_exchange_weak(count, count + 1, std::memory_order_relaxed));
        plugin.getSelf().getLogger().info(
            "MagicStar mixed_block stage=submitted broadcast_id={} packet_id=21 x={} y={} z={} flags={} layer={} "
            "sequence2168={} runtime2168={} sequence2193={} runtime2193={}",
            count + 1, p2168.x, p2168.y, p2168.z, p2168.flags, p2168.layer,
            p2168.sequence, p2168.runtimeId, p2193.sequence, p2193.runtimeId);
    } catch (...) {}
}
} // namespace magicstar
#endif
