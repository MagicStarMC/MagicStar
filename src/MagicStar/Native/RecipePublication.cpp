#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/Native/PacketEgress.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/PacketAdapters/P1001/P1001BodyPacket.h"
#include "MagicStar/PacketAdapters/P2168/P2168CraftingData.h"
#include "MagicStar/PacketAdapters/P2193/P2193WorldEgress.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/network/MinecraftPacketIds.h"

#include <memory>
#include <string>
#include <utility>

namespace magicstar {

using native::sessionIdentity;
using packet_adapters::P2193WorldSendDisposition;

RecipeRoute MagicStar::RouteP2168RecipeSend(
    NetworkIdentifier const& source, LatestConnectionSelection const& expected,
    RecipeTraffic traffic, P2168RecipeState::PendingPacket& packet,
    P2168RecipeState::Catalog& catalog) {
  const auto identity = sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(identity, expected);
  if (!record || !expected.item_binding ||
      record->p2168_inventory.binding() != expected.item_binding) {
    return RecipeRoute::Rejected;
  }
  return record->p2168_p2259_recipes.route(traffic, packet, catalog);
}

bool MagicStar::AdvanceP2168RecipeSend(
    NetworkIdentifier const& source, LatestConnectionSelection const& expected,
    P2168RecipeState::Catalog published, P2168RecipeState::PendingPacket& next,
    P2168RecipeState::Catalog& catalog) {
  const auto identity = sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(identity, expected);
  if (!record || record->p2168_inventory.binding() != expected.item_binding) return false;
  record->p2168_p2259_recipes.advance(std::move(published), next, catalog);
  return true;
}

void MagicStar::SendP2168Recipes(
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId,
    LatestConnectionSelection const& selected,
    native::PacketSend const& origin
) {
    using Status = packet_adapters::P2225InventoryConversionStatus;
    const auto reject = [&](MinecraftPacketIds id) {
        getSelf().getLogger().warn(
            "MagicStar p2168_join stage=outbound_rejected sequence={} packet_id={}",
            selected.sequence, static_cast<int>(id));
        rejectLatestStartGame(source, recipientSubId, selected);
    };
    if (!selected.item_binding || recipientSubId != SubClientId::PrimaryClient ||
        packet.mSenderSubId != SubClientId::PrimaryClient) {
        reject(packet.getId());
        return;
    }
    try {
        BinaryStream stream;
        packet.write(stream);
        auto pending = std::make_unique<packet_adapters::P1001BodyPacket>(
            packet, std::move(stream.mBuffer));
        P2168RecipeState::Catalog catalog;
        const auto traffic = packet.getId() == MinecraftPacketIds::CraftingData
                                 ? RecipeTraffic::Directory : RecipeTraffic::Unlocks;
        switch (RouteP2168RecipeSend(source, selected, traffic, pending, catalog)) {
        case RecipeRoute::Deferred:
            return;
        case RecipeRoute::Rejected:
            reject(packet.getId());
            return;
        case RecipeRoute::Ready:
            break;
        }
        while (pending) {
            std::string target;
            P2168RecipeState::Catalog published;
            Status status;
            const auto id = pending->getId();
            if (id == MinecraftPacketIds::CraftingData) {
                using Catalog = packet_adapters::P2168RecipeCatalog;
                auto next = catalog ? std::make_shared<Catalog>(*catalog) : std::make_shared<Catalog>();
                status = packet_adapters::ConvertP2225CraftingDataToP2168(
                    pending->body(), *selected.item_binding, target, nullptr, next.get());
                published = std::move(next);
            } else {
                status = packet_adapters::ConvertP2225RecipeUnlocksToP2168(pending->body(), *catalog, target);
            }
            if (status != Status::Converted || !IsLatestConnectionCurrent(source, selected)) {
                reject(id);
                return;
            }
            const packet_adapters::P1001BodyPacket projected(*pending, std::move(target));
            if (!origin.sendCurrent(*this, source, projected, recipientSubId, selected) ||
                !origin.matchesRecipient(*this, source, projected, recipientSubId, selected)) return;
            pending.reset();
            if (!AdvanceP2168RecipeSend(source, selected, std::move(published), pending, catalog)) {
                // An identity collision can invalidate a still-retained record.
                // Retire that sender so it cannot later expose a stuck queue.
                rejectLatestStartGame(source, recipientSubId, selected);
                return;
            }
        }
    } catch (...) {
        rejectLatestStartGame(source, recipientSubId, selected);
    }
}

P2193WorldPublication::Selection MagicStar::SelectP2193RecipeSend(
    LatestConnectionSelection const& expected, packet_adapters::P2193WorldRoute route) {
  if (expected.protocol != 2193 || expected.disposition != LatestStartGameDisposition::Joining) return {};
  std::scoped_lock lock(mIngressMutex);
  const auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  if (!record) return {};
  const auto* world = record->p2193_world.outbound();
  if (!world) return {};
  return world->select(route, record->p2193_resources.stackConfirmed());
}

RecipeRoute MagicStar::RouteP2193RecipeSend(
    LatestConnectionSelection const& expected, P2193WorldPublication::Binding const& binding,
    RecipeTraffic traffic, P2193RecipeState::PendingPacket& packet, P2193RecipeState::Catalog& catalog) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  const auto* world = record ? record->p2193_world.outbound() : nullptr;
  if (!world || world->itemBinding() != binding) return RecipeRoute::Rejected;
  return record->p2193_recipes.route(traffic, packet, catalog);
}

bool MagicStar::AdvanceP2193RecipeSend(
    LatestConnectionSelection const& expected, P2193WorldPublication::Binding const& binding,
    P2193RecipeState::Catalog published, P2193RecipeState::PendingPacket& next,
    P2193RecipeState::Catalog& catalog) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  const auto* world = record ? record->p2193_world.outbound() : nullptr;
  if (!world || world->itemBinding() != binding) return false;
  record->p2193_recipes.advance(std::move(published), next, catalog);
  return true;
}

void MagicStar::SendP2193Recipes(
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId,
    LatestConnectionSelection const& selected,
    native::PacketSend const& origin
) {
    using Disposition = P2193WorldSendDisposition;
    using packet_adapters::DescribeP2193WorldPacket;
    auto id = packet.getId();
    const auto route = DescribeP2193WorldPacket(static_cast<std::uint32_t>(id));
    try {
        const auto world = SelectP2193RecipeSend(selected, route);
        if (world.disposition == Disposition::Skip) return;
        if (world.disposition == Disposition::Forward) {
            BinaryStream stream;
            packet.write(stream);
            auto pending = std::make_unique<packet_adapters::P1001BodyPacket>(
                packet, std::move(stream.mBuffer));
            P2193RecipeState::Catalog catalog;
            const auto traffic = id == MinecraftPacketIds::CraftingData
                                     ? RecipeTraffic::Directory : RecipeTraffic::Unlocks;
            const auto decision = RouteP2193RecipeSend(selected, world.itemBinding, traffic, pending, catalog);
            if (decision == RecipeRoute::Deferred) return;
            if (decision == RecipeRoute::Ready) {
                for (;;) {
                    id = pending->getId();
                    auto projection = packet_adapters::PrepareP2193WorldPayload(
                        DescribeP2193WorldPacket(static_cast<std::uint32_t>(id)),
                        std::string(pending->body()), {0, world.itemBinding.get(), catalog.get(), nullptr});
                    if (projection.disposition == Disposition::Reject) break;
                    if (projection.disposition == Disposition::Forward) {
                        if (!IsLatestConnectionCurrent(source, selected)) break;
                        const packet_adapters::P1001BodyPacket outgoing(*pending, std::move(projection.bytes));
                        if (!native::SendP2193Current(*this, source, outgoing, recipientSubId, selected, origin)) return;
                    }
                    pending.reset();
                    if (!AdvanceP2193RecipeSend(
                            selected, world.itemBinding, std::move(projection.nextRecipes), pending, catalog)) break;
                    if (!pending) return;
                }
            }
        }
        getSelf().getLogger().info(
            "MagicStar p2193_join stage=egress_rejected sequence={} packet_id={}",
            selected.sequence, static_cast<int>(id));
    } catch (...) {}
    rejectLatestStartGame(source, recipientSubId, selected);
}

} // namespace magicstar
#endif
