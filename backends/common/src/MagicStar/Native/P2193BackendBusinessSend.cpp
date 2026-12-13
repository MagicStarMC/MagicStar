#include "MagicStar/Native/NetworkHookEntrypoints.h"

#include "MagicStar/MagicStar.h"
#include "MagicStar/Native/P2193BackendBusiness.h"
#include "ll/api/io/Logger.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/network/ClientNetworkSystem.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/Packet.h"
#include "mc/network/ServerNetworkSystem.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <variant>
#include <vector>

namespace magicstar::native {
namespace {

using Phase = P2193BackendConnectionPhase;
using BusinessStatus = packet_adapters::P2193BackendBusinessStatus;

enum class SendRoute { Control, Business, Reject };

constexpr std::array kObservedPacketIds{
    MinecraftPacketIds::NetworkSettings,
    MinecraftPacketIds::PlayStatus,
    MinecraftPacketIds::StartGame,
    MinecraftPacketIds::ItemRegistryPacket,
};
constexpr unsigned kObservationLimitPerPacket = 8;
std::array<std::atomic<unsigned>, kObservedPacketIds.size()> observedSends{};
constexpr unsigned kSendRejectionLimit = 128;
std::atomic<unsigned> rejectedSends{};

bool takeSendLog(std::atomic<unsigned>& loggedCount, unsigned limit) noexcept {
    auto count = loggedCount.load(std::memory_order_relaxed);
    while (count < limit) {
        if (loggedCount.compare_exchange_weak(count, count + 1, std::memory_order_relaxed)) return true;
    }
    return false;
}

void observeSend(MagicStar& plugin, Packet const& packet) noexcept {
    try {
        const auto id = packet.getId();
        for (std::size_t index = 0; index < kObservedPacketIds.size(); ++index) {
            if (id != kObservedPacketIds[index]) continue;
            auto callback = plugin.enterNativeCallback();
            if (callback && takeSendLog(observedSends[index], kObservationLimitPerPacket)) {
                plugin.getSelf().getLogger().info("MagicStar p2193_backend_business stage=native_send_returned id={}",
                                                  static_cast<int>(id));
            }
            return;
        }
    } catch (...) {
        // The resident send already completed. Diagnostic failures stay local.
    }
}

template <class Status>
void logSendRejection(MagicStar& plugin, MinecraftPacketIds id, Status status) noexcept {
    if (!takeSendLog(rejectedSends, kSendRejectionLimit)) return;
    try {
        plugin.getSelf().getLogger().warn("MagicStar p2193_backend_business stage=egress_rejected id={} status={}",
                                          static_cast<int>(id), status);
    } catch (...) {}
}

SendRoute selectSendRoute(Phase phase, MinecraftPacketIds id) noexcept {
    using Id = MinecraftPacketIds;
    if (id == Id::PlayStatus || id == Id::Disconnect) return SendRoute::Control;
    switch (phase) {
    case Phase::SettingsProbe:
    case Phase::AwaitingLogin:
        return id == Id::NetworkSettings ? SendRoute::Control : SendRoute::Reject;
    case Phase::Authenticating:
        return id == Id::ServerToClientHandshake ? SendRoute::Control : SendRoute::Reject;
    case Phase::Packs:
        if (id == Id::ResourcePacksInfo || id == Id::ResourcePackStack) return SendRoute::Business;
        if (id == Id::ResourcePackDataInfo || id == Id::ResourcePackChunkData) {
            const auto route = packet_adapters::P2193BackendBusinessEgressRoute(static_cast<std::uint32_t>(id));
            if (route.disposition == packet_adapters::P2193BackendBusinessDisposition::VerifiedPassThrough)
                return SendRoute::Business;
        }
        return SendRoute::Reject;
    case Phase::Joining:
    case Phase::Ready:
        return SendRoute::Business;
    case Phase::Native:
    case Phase::Closing:
        return SendRoute::Reject;
    }
    return SendRoute::Reject;
}

void dispatchSend(MagicStar& plugin, NetworkSystem& network, NetworkIdentifier const& recipient,
                  Packet const& packet, SubClientId recipientSubId,
                  P2193BackendSendSelection const& selected, SingleSend origin) {
    if (selected.phase == Phase::Native) {
        if (!plugin.IsP2193BackendSendCurrent(network, recipient, selected)) return;
        origin(network, recipient, packet, recipientSubId);
        observeSend(plugin, packet);
        return;
    }

    auto id = MinecraftPacketIds::KeepAlive;
    try {
        id = packet.getId();
        if (selected.connection.protocol != 2225 || !selected.connection.peer ||
            recipientSubId != SubClientId::PrimaryClient || packet.mSenderSubId != SubClientId::PrimaryClient) {
            logSendRejection(plugin, id, "unsupported_route");
            return;
        }

        const auto route = selectSendRoute(selected.phase, id);
        if (route == SendRoute::Reject || (route == SendRoute::Business && plugin.isStopping())) {
            logSendRejection(plugin, id, "wrong_phase");
            return;
        }

        P2193PreparedNativeBusinessEgress prepared;
        if (route == SendRoute::Business) {
            if (!selected.publication) {
                logSendRejection(plugin, id, "missing_publication");
                return;
            }
            const auto status = PrepareP2193NativeBusinessEgressForP2225(packet, *selected.publication, prepared);
            if ((status != BusinessStatus::Converted && status != BusinessStatus::VerifiedPassThrough) ||
                !prepared.packet) {
                logSendRejection(plugin, id, static_cast<int>(status));
                return;
            }
        }

        // Native sends can reenter the server. Check the captured generation before handing it the body.
        const auto* delivery = prepared.packet ? &prepared.delivery : nullptr;
        if (!plugin.IsP2193BackendSendCurrent(network, recipient, selected) ||
            !plugin.ArmP2193BackendSend(selected, packet, delivery)) {
            logSendRejection(plugin, id, "stale_recipient");
            return;
        }
        try {
            origin(network, recipient, prepared.packet ? *prepared.packet : packet, recipientSubId);
        } catch (...) {
            plugin.AbortP2193BackendSend(selected);
            throw;
        }
        plugin.CommitP2193BackendSend(network, recipient, selected, packet, delivery);
        observeSend(plugin, packet);
    } catch (...) {
        logSendRejection(plugin, id, "send_exception");
    }
}

template <class Network, class BulkSend>
void sendBulk(std::vector<NetworkIdentifierWithSubId> const& recipients, Packet const& packet,
              Network&& getNetwork, BulkSend&& origin, SingleSend singleOrigin) {
    auto& plugin = MagicStar::getInstance();
    auto callback = plugin.enterNativeCallback();
    if ((!callback && !plugin.isStopping()) || recipients.empty()) {
        origin(recipients, packet);
        return;
    }

    NetworkSystem& network = getNetwork();
    std::vector<NetworkIdentifierWithSubId> targetIds;
    std::vector<P2193BackendSendSelection> selections;
    bool allNative = true;
    try {
        targetIds = recipients;
        selections.reserve(targetIds.size());
        for (auto const& target : targetIds) {
            const auto& selected = selections.emplace_back(plugin.SelectP2193BackendSend(network, target.id));
            allNative &= selected.phase == Phase::Native;
        }
    } catch (...) {
        logSendRejection(plugin, packet.getId(), "recipient_capture_failed");
        return;
    }

    if (allNative) {
        for (std::size_t index = 0; index < targetIds.size(); ++index) {
            if (!plugin.IsP2193BackendSendCurrent(network, targetIds[index].id, selections[index])) {
                allNative = false;
                break;
            }
        }
        if (allNative) {
            origin(targetIds, packet);
            observeSend(plugin, packet);
            return;
        }
    }

    // The native origin for an earlier recipient can replace another slot in this batch.
    for (std::size_t index = 0; index < targetIds.size(); ++index) {
        const auto& target = targetIds[index];
        dispatchSend(plugin, network, target.id, packet, target.subClientId, selections[index], singleOrigin);
    }
}

} // namespace

void sendP2193BusinessSingle(NetworkSystem& network, NetworkIdentifier const& recipient, Packet const& packet,
                             SubClientId recipientSubId, SingleSend origin) {
    auto& plugin = MagicStar::getInstance();
    auto callback = plugin.enterNativeCallback();
    if (!callback && !plugin.isStopping()) {
        origin(network, recipient, packet, recipientSubId);
        return;
    }
    const auto selected = plugin.SelectP2193BackendSend(network, recipient);
    dispatchSend(plugin, network, recipient, packet, recipientSubId, selected, origin);
}

void sendP2193BusinessToMultiple(NetworkSystem& network, std::vector<NetworkIdentifierWithSubId> const& recipients,
                                 Packet const& packet, MultipleSendOrigin const& origin, SingleSend singleOrigin) {
    sendBulk(recipients, packet, [&]() -> NetworkSystem& { return network; },
             [&](auto const& targets, Packet const& body) { (network.*origin)(targets, body); }, singleOrigin);
}

void broadcastP2193Business(LoopbackPacketSender& sender, std::vector<NetworkIdentifierWithSubId> const& recipients,
                            Packet const& packet, BroadcastOrigin const& origin, SingleSend singleOrigin) {
    sendBulk(recipients, packet, [&]() -> NetworkSystem& {
        return std::visit(
            [](auto const& reference) -> NetworkSystem& { return reference.get(); },
            static_cast<ClientOrServerNetworkSystemRef::BaseT&>(sender.mNetwork.get()));
    }, [&](auto const& targets, Packet const& body) { (sender.*origin)(targets, body); }, singleOrigin);
}

} // namespace magicstar::native
