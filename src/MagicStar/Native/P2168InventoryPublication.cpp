#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD

#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/PacketAdapters/Common/InventoryFeedbackObservation.h"
#include "MagicStar/PacketAdapters/P1001/P1001BodyPacket.h"
#include "MagicStar/PacketAdapters/P2168/P2168InventoryEgress.h"
#include "MagicStar/PacketAdapters/P2168/P2168ItemRegistry.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/network/MinecraftPacketIds.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <variant>

namespace magicstar {

P2168InventoryDelivery MagicStar::PrepareP2168InventoryPacket(
    NetworkIdentifier const& source, Packet const& packet,
    LatestConnectionSelection const& selected, std::uint32_t packet_id,
    std::string&& native, std::string& target) {
    using Delivery = P2168InventoryDelivery;
    using Status = packet_adapters::P2168InventoryStatus;
    if (selected.item_binding) {
      const auto status = packet_adapters::ConvertP2168BoundInventory(
          packet_id, native, target, *selected.item_binding);
      return status == Status::Converted ? Delivery::kImmediate : Delivery::kRejected;
    }
    if (native.empty() || native.size() > packet_adapters::kP2168InventoryBodyBudget)
      return Delivery::kRejected;

    auto status = packet_adapters::ConvertP2168BootstrapInventory(packet_id, native, target);
    // A binding cannot resolve an unsupported stack response. Other packets
    // use Unsupported to wait for item IDs from the pending registry.
    if (packet_id == static_cast<std::uint32_t>(MinecraftPacketIds::ItemStackResponse) &&
        status != Status::Converted) return Delivery::kRejected;
    auto saved = std::make_unique<packet_adapters::P1001BodyPacket>(packet, std::move(native));
    std::shared_ptr<const packet_adapters::P2168ItemBinding> binding;
    const auto delivery = RouteP2168EarlyInventory(source, selected, status, saved, binding);
    if (delivery != Delivery::kImmediate) return delivery;
    if (binding) {
      status = packet_adapters::ConvertP2168BoundInventory(packet_id, saved->body(), target, *binding);
    }
    return status == Status::Converted ? Delivery::kImmediate : Delivery::kRejected;
}

void MagicStar::SendP2168ItemRegistry(
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId,
    LatestConnectionSelection const& selected,
    native::PacketSend const& origin
) {
    try {
      // A single binding is published for the primary player's connection.
      if (selected.disposition != LatestStartGameDisposition::Convert ||
          recipientSubId != SubClientId::PrimaryClient ||
          packet.mSenderSubId != SubClientId::PrimaryClient) {
        rejectLatestStartGame(source, recipientSubId, selected);
        return;
      }
      BinaryStream stream;
      packet.write(stream);
      packet_adapters::P2168PreparedItemRegistry prepared;
      if (packet_adapters::PrepareP2168ItemRegistry(
              stream.mBuffer, native::Sha256Lowercase, prepared) !=
          packet_adapters::P2168ItemRegistryStatus::Converted) {
        rejectLatestStartGame(source, recipientSubId, selected);
        return;
      }
      packet_adapters::P1001BodyPacket registry_packet(
          packet, std::move(prepared.body));
      const auto binding = std::move(prepared.binding);
      if (!BeginP2168ItemRegistrySend(source, selected) ||
          !IsLatestConnectionCurrent(source, selected)) {
        rejectLatestStartGame(source, recipientSubId, selected);
        return;
      }
      // The native send runs without the ingress lock; publication rechecks
      // this generation.
      if (!origin.sendCurrent(*this, source, registry_packet, recipientSubId, selected)) return;
      std::size_t flushed = 0;
      for (;;) {
        if (!origin.matchesRecipient(*this, source, registry_packet, recipientSubId, selected)) return;
        const auto step = AdvanceP2168ItemRegistrySend(source, selected, binding);
        if (std::holds_alternative<P2168InventoryState::Published>(step)) break;
        const auto* pending = std::get_if<P2168InventoryState::Batch>(&step);
        if (!pending) {
          rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        for (const auto& saved : *pending) {
          std::string target;
          const auto status = packet_adapters::ConvertP2168BoundInventory(
              static_cast<std::uint32_t>(saved->getId()), saved->body(), target, *binding);
          if (status != packet_adapters::P2168InventoryStatus::Converted ||
              !IsLatestConnectionCurrent(source, selected)) {
            getSelf().getLogger().warn(
                "MagicStar p2168_join stage=deferred_inventory_rejected sequence={} packet_id={} bytes={} status={}",
                selected.sequence, static_cast<int>(saved->getId()), saved->body().size(), static_cast<int>(status));
            rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          packet_adapters::P1001BodyPacket projected(*saved, std::move(target));
          if (!origin.sendCurrent(*this, source, projected, recipientSubId, selected)) return;
          if (saved->getId() == MinecraftPacketIds::ItemStackResponse && InventoryObservationEnabled()) {
            if (const auto responses = packet_adapters::ReadInventoryResponseObservation(saved->body()))
              ObserveInventoryResponses(selected, *responses);
          }
          ObserveInventoryUpdate(selected, saved->getId(), projected.body());
          ++flushed;
        }
      }
      if (flushed) {
        getSelf().getLogger().info("MagicStar p2168_join stage=inventory_flushed sequence={} packets={}",
                                          selected.sequence, flushed);
      }
    } catch (...) {
      rejectLatestStartGame(source, recipientSubId, selected);
    }
}

bool MagicStar::BeginP2168ItemRegistrySend(
    NetworkIdentifier const& source,
    LatestConnectionSelection const& expected) {
  const auto identity = native::sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(identity, expected);
  return record && record->p2168_inventory.beginRegistrySend();
}

P2168InventoryDelivery MagicStar::RouteP2168EarlyInventory(
    NetworkIdentifier const& source, LatestConnectionSelection const& expected,
    packet_adapters::P2168InventoryStatus bootstrap_status,
    std::unique_ptr<packet_adapters::P1001BodyPacket>& packet,
    std::shared_ptr<const packet_adapters::P2168ItemBinding>& binding) {
  const auto identity = native::sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(identity, expected);
  return record ? record->p2168_inventory.route(bootstrap_status, packet, binding)
                : P2168InventoryDelivery::kRejected;
}

P2168InventoryState::RegistrySendStep MagicStar::AdvanceP2168ItemRegistrySend(
    NetworkIdentifier const& source, LatestConnectionSelection const& expected,
    P2168InventoryState::BindingPtr const& binding) {
  if (!binding) return P2168InventoryState::Rejected{};
  const auto identity = native::sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(identity, expected);
  if (!record) return P2168InventoryState::Rejected{};
  return record->p2168_inventory.advanceRegistrySend(binding);
}

} // namespace magicstar

#endif
