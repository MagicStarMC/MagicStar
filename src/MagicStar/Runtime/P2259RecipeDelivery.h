#pragma once

#include "MagicStar/PacketAdapters/P2259/P2259CraftingBlocks.h"
#include "MagicStar/Runtime/RecipeDelivery.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace magicstar {

// withCurrent holds the ingress lock only for queue transitions. The caller
// closes this generation's queue on failure, including an uncertain send.
template<class Packet>
[[nodiscard]] bool DispatchP2259Recipes(
    std::uint64_t generation, RecipeTraffic traffic, std::shared_ptr<const Packet> packet,
    auto&& withCurrent, auto&& send
) {
    using namespace packet_adapters;
    using Delivery = RecipeDelivery<Packet, P2168RecipeCatalog>;
    using Head = typename Delivery::OwnedRecipeSend;
    std::optional<Head> head;
    if (!withCurrent([&](Delivery& queue) {
            return queue.routeOwned(generation, traffic, std::move(packet), head) != RecipeRoute::Rejected;
        })) return false;

    while (head) {
        const auto ticket = head->ticket;
        std::optional<Head> next;
        typename Delivery::Catalog published;
        std::string body;
        if (head->traffic == RecipeTraffic::Directory) {
            auto names = head->catalog ? std::make_shared<P2168RecipeCatalog>(*head->catalog)
                                       : std::make_shared<P2168RecipeCatalog>();
            if (!p2259::ProjectCraftingBlocks(head->packet->body(), body, names.get())) return false;
            published = std::move(names);
        } else {
            if (!head->catalog) return false;
            if (ConvertP2225RecipeUnlocksToP2168(head->packet->body(), *head->catalog, body) !=
                P2225InventoryConversionStatus::Converted) {
                if (!withCurrent([&](Delivery& queue) { return queue.skipOwnedUnlockBeforeCall(ticket, next); }))
                    return false;
                head = std::move(next);
                continue;
            }
        }
        const Packet projected(*head->packet, std::move(body));
        if (!withCurrent([&](Delivery& queue) { return queue.markOwnedCallStarted(ticket); }) ||
            !send(projected) ||
            !withCurrent([&](Delivery& queue) {
                return queue.markOwnedCallReturned(ticket) && queue.commitOwned(ticket, std::move(published), next);
            })) return false;
        head = std::move(next);
    }
    return true;
}

} // namespace magicstar
