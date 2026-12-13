#include "MagicStar/Native/P2168BackendBusinessSend.h"

#include "MagicStar/MagicStar.h"
#include "MagicStar/Native/P2168BackendBusiness.h"
#include "ll/api/io/Logger.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/network/ClientNetworkSystem.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/Packet.h"
#include "mc/network/ServerNetworkSystem.h"

#include <atomic>
#include <cstddef>
#include <variant>

namespace magicstar::native {
namespace {

using Phase = P2168BackendPhase;
using Id = MinecraftPacketIds;
using BusinessStatus = packet_adapters::P2168BackendBusinessStatus;
using Disposition = packet_adapters::P2168BackendBusinessDisposition;

enum class SendRoute { Control, Business, Reject };

constexpr unsigned kSendRejectionLogLimit = 64;
std::atomic<unsigned> loggedRejections{};

template <class Status>
void logSendRejection(MagicStar& plugin, Id id, Status status) noexcept {
    auto count = loggedRejections.load(std::memory_order_relaxed);
    while (count < kSendRejectionLogLimit) {
        if (loggedRejections.compare_exchange_weak(count, count + 1, std::memory_order_relaxed)) {
            try {
                plugin.getSelf().getLogger().warn("MagicStar p2168_backend_business stage=egress_rejected id={} status={}",
                                                  static_cast<int>(id), status);
            } catch (...) {}
            return;
        }
    }
}

SendRoute selectSendRoute(Phase phase, Id id) noexcept {
    if (phase == Phase::SettingsOnly || phase == Phase::AwaitingLogin) {
        return id == Id::NetworkSettings ? SendRoute::Control : SendRoute::Reject;
    }
    if (id == Id::PlayStatus || id == Id::Disconnect) return SendRoute::Control;

    const bool resourcePack = id == Id::ResourcePacksInfo || id == Id::ResourcePackStack ||
                              id == Id::ResourcePackDataInfo || id == Id::ResourcePackChunkData;
    const auto disposition = packet_adapters::P2168BackendBusinessEgressRoute(static_cast<std::uint32_t>(id));
    switch (phase) {
    case Phase::Authenticating:
        return id == Id::ServerToClientHandshake ? SendRoute::Control : SendRoute::Reject;
    case Phase::Packs:
        return resourcePack && disposition == Disposition::VerifiedPassThrough ? SendRoute::Business
                                                                               : SendRoute::Reject;
    case Phase::Joining:
    case Phase::Ready:
        return !resourcePack && disposition != Disposition::Reject ? SendRoute::Business : SendRoute::Reject;
    case Phase::Native:
    case Phase::SettingsOnly:
    case Phase::AwaitingLogin:
    case Phase::Closing:
        return SendRoute::Reject;
    }
    return SendRoute::Reject;
}

void dispatchSend(MagicStar& plugin, NetworkSystem& network, NetworkIdentifier const& recipient,
                  Packet const& packet, SubClientId recipientSubId,
                  P2168BackendSendSelection const& selected, SingleSend origin) {
    if (selected.phase == Phase::Native) {
        if (plugin.IsP2168BackendSendCurrent(network, recipient, selected)) {
            origin(network, recipient, packet, recipientSubId);
        }
        return;
    }

    auto id = static_cast<Id>(0);
    try {
        id = packet.getId();
        if (selected.connection.protocol != 2225 || !selected.connection.peer ||
            recipientSubId != SubClientId::PrimaryClient || packet.mSenderSubId != SubClientId::PrimaryClient) {
            logSendRejection(plugin, id, "unsupported_route");
            return;
        }

        const auto route = selectSendRoute(selected.phase, id);
        if (route == SendRoute::Reject || (route == SendRoute::Business && plugin.isStopping())) {
            logSendRejection(plugin, id, "route_rejected");
            return;
        }

        P2168PreparedNativeBusinessEgress prepared;
        if (route == SendRoute::Business) {
            if (!selected.definitions || !selected.publication) {
                logSendRejection(plugin, id, "missing_business_state");
                return;
            }
            const auto status = PrepareP2168NativeBusinessEgressForP2225(
                packet, *selected.definitions, *selected.publication, prepared);
            if ((status != BusinessStatus::Converted && status != BusinessStatus::VerifiedPassThrough) ||
                !prepared.packet) {
                logSendRejection(plugin, id, static_cast<int>(status));
                return;
            }
        }

        // Serialization can reenter the host before the original send gets the prepared body.
        const auto* delivery = prepared.packet ? &prepared.delivery : nullptr;
        if (!plugin.IsP2168BackendSendCurrent(network, recipient, selected)) {
            logSendRejection(plugin, id, "stale_recipient");
            return;
        }
        if (!plugin.ArmP2168BackendSend(selected, packet, delivery)) {
            logSendRejection(plugin, id, "phase_rejected");
            return;
        }
        try {
            origin(network, recipient, prepared.packet ? *prepared.packet : packet, recipientSubId);
        } catch (...) {
            plugin.AbortP2168BackendSend(selected);
            throw;
        }
        plugin.CommitP2168BackendSend(network, recipient, selected, packet, delivery);
    } catch (...) {
        logSendRejection(plugin, id, "send_exception");
    }
}

template <class GetNetwork, class BulkSend>
void sendBulk(std::vector<NetworkIdentifierWithSubId> const& recipients, Packet const& packet,
              GetNetwork&& getNetwork, BulkSend&& origin, SingleSend singleOrigin) {
    auto& plugin = MagicStar::getInstance();
    auto callback = plugin.enterNativeCallback();
    if ((!callback && !plugin.isStopping()) || recipients.empty()) {
        origin(recipients, packet);
        return;
    }

    NetworkSystem* network;
    std::vector<NetworkIdentifierWithSubId> targetIds;
    std::vector<P2168BackendSendSelection> selections;
    bool allNative = true;
    try {
        network = &getNetwork();
        targetIds = recipients;
        selections.reserve(targetIds.size());
        for (auto const& target : targetIds) {
            const auto& selected = selections.emplace_back(plugin.SelectP2168BackendSend(*network, target.id));
            allNative &= selected.phase == Phase::Native;
        }
    } catch (...) {
        try {
            logSendRejection(plugin, packet.getId(), "recipient_capture_failed");
        } catch (...) {}
        return;
    }

    if (allNative) {
        for (std::size_t index = 0; index < targetIds.size(); ++index) {
            if (!plugin.IsP2168BackendSendCurrent(*network, targetIds[index].id, selections[index])) {
                allNative = false;
                break;
            }
        }
        if (allNative) {
            origin(targetIds, packet);
            return;
        }
    }

    // An earlier send can replace a later recipient's slot in the captured batch.
    for (std::size_t index = 0; index < targetIds.size(); ++index) {
        const auto& target = targetIds[index];
        dispatchSend(plugin, *network, target.id, packet, target.subClientId, selections[index], singleOrigin);
    }
}

} // namespace

void sendP2168BusinessSingle(NetworkSystem& network, NetworkIdentifier const& recipient, Packet const& packet,
                             SubClientId recipientSubId, SingleSend origin) {
    auto& plugin = MagicStar::getInstance();
    auto callback = plugin.enterNativeCallback();
    if (!callback && !plugin.isStopping()) {
        origin(network, recipient, packet, recipientSubId);
        return;
    }
    const auto selected = plugin.SelectP2168BackendSend(network, recipient);
    dispatchSend(plugin, network, recipient, packet, recipientSubId, selected, origin);
}

void sendP2168BusinessToMultiple(NetworkSystem& network, std::vector<NetworkIdentifierWithSubId> const& recipients,
                                 Packet const& packet, MultipleSendOrigin const& origin, SingleSend singleOrigin) {
    sendBulk(recipients, packet, [&]() -> NetworkSystem& { return network; },
             [&](auto const& targets, Packet const& body) { (network.*origin)(targets, body); }, singleOrigin);
}

void broadcastP2168Business(LoopbackPacketSender& sender, std::vector<NetworkIdentifierWithSubId> const& recipients,
                            Packet const& packet, BroadcastOrigin const& origin, SingleSend singleOrigin) {
    sendBulk(recipients, packet, [&]() -> NetworkSystem& {
        return std::visit(
            [](auto const& reference) -> NetworkSystem& { return reference.get(); },
            static_cast<ClientOrServerNetworkSystemRef::BaseT&>(sender.mNetwork.get()));
    }, [&](auto const& targets, Packet const& body) { (sender.*origin)(targets, body); }, singleOrigin);
}

} // namespace magicstar::native
