#include "MagicStar/PacketAdapters/P2168/P2168CraftingData.h"
#include "MagicStar/PacketAdapters/P2193/P2193CraftingDirectory.h"
#include "MagicStar/Runtime/P2168InventoryBootstrap.h"
#include "MagicStar/Runtime/RecipeDelivery.h"

#include <cstddef>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>

namespace magicstar::tests {
namespace {

struct MockPacket {
    std::string bytes;

    std::string_view body() const noexcept { return bytes; }
};

struct MockItemBinding {};

using Bootstrap = P2168InventoryBootstrap<MockPacket, MockItemBinding>;
using Delivery = P2168InventoryDelivery;
using Status = packet_adapters::P2168InventoryStatus;

void require(bool condition, char const* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void testImmediateAndInvalidRoutes() {
    Bootstrap bootstrap;
    Bootstrap::BindingPtr binding;
    auto published = std::make_shared<const MockItemBinding>();
    auto competing = std::make_shared<const MockItemBinding>();

    require(!bootstrap.ready() && !bootstrap.binding(), "fresh bootstrap exposed a binding");
    require(std::holds_alternative<Bootstrap::Rejected>(bootstrap.advanceRegistrySend(published)),
            "registry published before its send began");

    std::unique_ptr<MockPacket> missing;
    require(bootstrap.route(Status::Converted, missing, binding) == Delivery::kRejected,
            "pending registry accepted a missing packet");

    auto packet = std::make_unique<MockPacket>("converted");
    const auto* original = packet.get();
    require(bootstrap.route(Status::Malformed, packet, binding) == Delivery::kRejected && packet.get() == original,
            "pending registry consumed a malformed packet");
    require(bootstrap.route(Status::TooLarge, packet, binding) == Delivery::kRejected && packet.get() == original,
            "pending registry consumed a packet with oversized bootstrap conversion");
    require(bootstrap.route(Status::Converted, packet, binding) == Delivery::kImmediate
                && packet.get() == original && !binding,
            "empty pending queue did not allow an immediate bootstrap conversion");

    require(bootstrap.beginRegistrySend(), "registry send did not begin");
    require(!bootstrap.beginRegistrySend(), "sending registry accepted a repeated begin");
    require(std::holds_alternative<Bootstrap::Rejected>(bootstrap.advanceRegistrySend({})) && !bootstrap.ready(),
            "null registry binding published");
    require(std::holds_alternative<Bootstrap::Published>(bootstrap.advanceRegistrySend(published))
                && bootstrap.ready() && bootstrap.binding() == published,
            "empty queue did not publish the exact registry binding");
    require(!bootstrap.beginRegistrySend()
                && std::holds_alternative<Bootstrap::Rejected>(bootstrap.advanceRegistrySend(competing))
                && bootstrap.binding() == published,
            "sent registry accepted a replacement send or binding");

    require(bootstrap.route(Status::Unsupported, missing, binding) == Delivery::kRejected && !binding,
            "sent registry accepted a missing packet");
    require(bootstrap.route(Status::Malformed, packet, binding) == Delivery::kRejected && !binding,
            "sent registry supplied a binding for a malformed packet");
    require(bootstrap.route(Status::Unsupported, packet, binding) == Delivery::kImmediate
                && packet.get() == original && binding == published,
            "sent registry did not expose its exact binding for immediate conversion");
}

void testReentrantDrainOrder() {
    Bootstrap bootstrap;
    Bootstrap::BindingPtr binding;
    auto published = std::make_shared<const MockItemBinding>();
    auto early = std::make_unique<MockPacket>();
    auto following = std::make_unique<MockPacket>("following");

    require(bootstrap.route(Status::Unsupported, early, binding) == Delivery::kDeferred && !early && !binding,
            "unsupported packet with an empty body was not deferred");
    require(bootstrap.route(Status::Converted, following, binding) == Delivery::kDeferred && !following && !binding,
            "bootstrap conversion overtook a deferred packet");
    require(bootstrap.beginRegistrySend(), "registry send with queued packets did not begin");

    require(std::holds_alternative<Bootstrap::Rejected>(bootstrap.advanceRegistrySend({})),
            "null binding released a queued batch");
    {
        const auto batch = std::get<Bootstrap::Batch>(bootstrap.advanceRegistrySend(published));
        require(batch.size() == 2 && batch[0]->body().empty() && batch[1]->body() == "following"
                    && !bootstrap.ready() && !bootstrap.binding(),
                "first batch lost ownership, order or the publication barrier");

        auto reentrant = std::make_unique<MockPacket>("reentrant");
        require(bootstrap.route(Status::Converted, reentrant, binding) == Delivery::kDeferred && !reentrant && !binding,
                "reentrant conversion overtook an in-flight batch");
    }
    {
        const auto batch = std::get<Bootstrap::Batch>(bootstrap.advanceRegistrySend(published));
        require(batch.size() == 1 && batch[0]->body() == "reentrant" && !bootstrap.ready() && !bootstrap.binding(),
                "reentrant batch did not keep publication pending");
    }
    require(std::holds_alternative<Bootstrap::Published>(bootstrap.advanceRegistrySend(published))
                && bootstrap.ready() && bootstrap.binding() == published,
            "registry binding stayed hidden after all batches drained");
}

void testPacketBudgetAcrossBatches() {
    Bootstrap bootstrap;
    Bootstrap::BindingPtr binding;
    auto published = std::make_shared<const MockItemBinding>();
    require(bootstrap.beginRegistrySend(), "packet budget registry send did not begin");
    for (std::size_t index = 0; index < 511; ++index) {
        auto packet = std::make_unique<MockPacket>();
        require(bootstrap.route(Status::Unsupported, packet, binding) == Delivery::kDeferred && !packet,
                "packet budget rejected a packet within its cap");
    }

    auto overflow = std::make_unique<MockPacket>();
    {
        const auto batch = std::get<Bootstrap::Batch>(bootstrap.advanceRegistrySend(published));
        require(batch.size() == 511, "packet budget first batch was incomplete");
        auto last = std::make_unique<MockPacket>();
        require(bootstrap.route(Status::Unsupported, last, binding) == Delivery::kDeferred && !last,
                "packet budget rejected its 512th packet");
        require(bootstrap.route(Status::Unsupported, overflow, binding) == Delivery::kRejected && overflow,
                "packet budget admitted a 513th packet while draining");
    }
    {
        const auto batch = std::get<Bootstrap::Batch>(bootstrap.advanceRegistrySend(published));
        require(batch.size() == 1, "packet budget second batch was incomplete");
        require(bootstrap.route(Status::Unsupported, overflow, binding) == Delivery::kRejected && overflow,
                "packet budget reset between batches");
    }
    require(std::holds_alternative<Bootstrap::Published>(bootstrap.advanceRegistrySend(published)) && bootstrap.ready(),
            "packet budget prevented publication after the final drain");
    require(bootstrap.route(Status::Unsupported, overflow, binding) == Delivery::kImmediate && binding == published,
            "packet budget restricted normal routing after publication");
}

void testBodyBudgetAcrossBatches() {
    Bootstrap bootstrap;
    Bootstrap::BindingPtr binding;
    auto published = std::make_shared<const MockItemBinding>();
    constexpr std::size_t budget = 8 * 1024 * 1024;

    auto oversized = std::make_unique<MockPacket>(std::string(budget + 1, 'x'));
    require(bootstrap.route(Status::Unsupported, oversized, binding) == Delivery::kRejected && oversized,
            "byte budget accepted a body larger than 8 MiB");
    oversized.reset();

    auto first = std::make_unique<MockPacket>(std::string(budget - 1, 'a'));
    require(bootstrap.route(Status::Unsupported, first, binding) == Delivery::kDeferred && !first,
            "byte budget rejected a body within its cap");
    require(bootstrap.beginRegistrySend(), "byte budget registry send did not begin");

    auto overflow = std::make_unique<MockPacket>("c");
    {
        const auto batch = std::get<Bootstrap::Batch>(bootstrap.advanceRegistrySend(published));
        require(batch.size() == 1 && batch[0]->body().size() == budget - 1,
                "byte budget first batch lost its body");
        auto last = std::make_unique<MockPacket>("b");
        require(bootstrap.route(Status::Converted, last, binding) == Delivery::kDeferred && !last,
                "byte budget rejected a body that fit exactly");
        require(bootstrap.route(Status::Converted, overflow, binding) == Delivery::kRejected && overflow,
                "byte budget ignored an in-flight body's bytes");
    }
    {
        const auto batch = std::get<Bootstrap::Batch>(bootstrap.advanceRegistrySend(published));
        require(batch.size() == 1 && batch[0]->body() == "b", "byte budget second batch lost its body");
        require(bootstrap.route(Status::Converted, overflow, binding) == Delivery::kRejected && overflow,
                "byte budget reset between batches");
    }
    require(std::holds_alternative<Bootstrap::Published>(bootstrap.advanceRegistrySend(published)) && bootstrap.ready(),
            "byte budget prevented publication after the final drain");
}

void testRecipeDeliveryOrder() {
    using Recipes = RecipeDelivery<MockPacket, packet_adapters::P2168RecipeCatalog>;
    using Traffic = RecipeTraffic;
    using Route = RecipeRoute;
    using ConvertStatus = packet_adapters::P2225InventoryConversionStatus;
    Recipes recipes;
    Recipes::Catalog catalog;
    const std::string initial("\1\0\0\0\2\5first\6second", 18);
    const std::string clear("\4\0\0\0\0", 5);
    const std::string later("\2\0\0\0\2\5first\6second", 18);
    auto early = std::make_unique<MockPacket>(initial);
    auto directory = std::make_unique<MockPacket>("first directory");
    require(recipes.route(Traffic::Unlocks, early, catalog) == Route::Deferred && !early && !catalog,
            "initial unlocks waited for their directory");
    require(recipes.route(Traffic::Directory, directory, catalog) == Route::Ready && directory && !catalog,
            "first directory has precedence over its queued unlocks");
    auto clearUnlocks = std::make_unique<MockPacket>(clear);
    auto replacement = std::make_unique<MockPacket>("replacing directory");
    auto anotherUnlock = std::make_unique<MockPacket>(later);
    require(recipes.route(Traffic::Unlocks, clearUnlocks, catalog) == Route::Deferred && !clearUnlocks &&
                recipes.route(Traffic::Directory, replacement, catalog) == Route::Deferred && !replacement,
            "directory send can reenter for unlocks and a replacement");

    auto first = std::make_shared<packet_adapters::P2168RecipeCatalog>();
    require(first->Insert("first"), "first recipe fixture");
    Recipes::PendingPacket next;
    recipes.advance(first, next, catalog);
    std::string projected;
    require(next && next->body() == initial && catalog == first &&
                packet_adapters::ConvertP2225RecipeUnlocksToP2168(next->body(), *catalog, projected) ==
                    ConvertStatus::Converted && projected == std::string("\1\0\0\0\1\5first", 11),
            "queued unlock was projected against the first directory after native send");
    require(recipes.route(Traffic::Unlocks, anotherUnlock, catalog) == Route::Deferred && !anotherUnlock,
            "unlock sent reentrantly during draining joined the tail");
    next.reset();
    recipes.advance({}, next, catalog);
    require(next && next->body() == clear &&
                packet_adapters::ConvertP2225RecipeUnlocksToP2168(next->body(), *catalog, projected) ==
                    ConvertStatus::Converted && projected == clear,
            "empty clear delivered before the replacement directory");
    next.reset();
    recipes.advance({}, next, catalog);
    require(next && next->body() == "replacing directory" && catalog == first,
            "replacement waited for earlier unlocks and received the previous directory");
    auto second = std::make_shared<packet_adapters::P2168RecipeCatalog>();
    require(second->Insert("second"), "replacement recipe fixture");
    next.reset();
    recipes.advance(second, next, catalog);
    require(next && next->body() == later && catalog == second &&
                packet_adapters::ConvertP2225RecipeUnlocksToP2168(next->body(), *catalog, projected) ==
                    ConvertStatus::Converted && projected == std::string("\2\0\0\0\1\6second", 12),
            "later unlock used the publication preceding it in the queue");
    next.reset();
    recipes.advance({}, next, catalog);
    require(!next, "one sender drained the full recipe queue");
    require(recipes.route(Traffic::Unlocks, directory, catalog) == Route::Ready && catalog == second,
            "drained recipe lane allowed a new sender");
    auto closing = std::make_unique<MockPacket>(clear);
    require(recipes.route(Traffic::Unlocks, closing, catalog) == Route::Deferred && !closing,
            "closing fixture has a deferred unlock");
    recipes.close();
    catalog.reset();
    require(recipes.route(Traffic::Directory, directory, catalog) == Route::Ready && !catalog,
            "closed recipe state cannot provide previous publication");
    recipes.advance(first, next, catalog);
    require(!next, "queued unlocks did not survive close");
}

void testRecipeDrainBudgets() {
    using Recipes = RecipeDelivery<MockPacket, packet_adapters::P2168RecipeCatalog>;
    using Traffic = RecipeTraffic;
    using Route = RecipeRoute;
    Recipes recipes;
    Recipes::Catalog catalog;
    auto directory = std::make_unique<MockPacket>("directory");
    require(recipes.route(Traffic::Directory, directory, catalog) == Route::Ready, "budget fixture reserved a send");
    for (std::size_t index = 0; index < 512; ++index) {
        auto update = std::make_unique<MockPacket>("a");
        require(recipes.route(Traffic::Unlocks, update, catalog) == Route::Deferred && !update,
                "deferred recipe fit packet budget");
    }
    auto published = std::make_shared<packet_adapters::P2168RecipeCatalog>();
    Recipes::PendingPacket next;
    recipes.advance(published, next, catalog);
    auto overflow = std::make_unique<MockPacket>("a");
    require(next && recipes.route(Traffic::Unlocks, overflow, catalog) == Route::Rejected && overflow,
            "popping a packet did not reset the drain count");

    recipes.close();
    constexpr auto budget = packet_adapters::kP2225InventoryBodyBudget;
    auto maximum = std::make_unique<MockPacket>(std::string(budget, 'r'));
    require(recipes.route(Traffic::Unlocks, maximum, catalog) == Route::Deferred && !maximum,
            "early body fit byte budget");
    require(recipes.route(Traffic::Directory, directory, catalog) == Route::Ready, "full early queue needs its directory");
    next.reset();
    recipes.advance(published, next, catalog);
    require(next && next->body().size() == budget &&
                recipes.route(Traffic::Directory, overflow, catalog) == Route::Rejected && overflow,
            "popping a body did not reset the drain bytes");
}

void testSkippedRecipeDirectories() {
    using Recipes = RecipeDelivery<MockPacket, packet_adapters::P2193RecipeCatalog>;
    using Traffic = RecipeTraffic;
    using Route = RecipeRoute;
    Recipes recipes;
    Recipes::Catalog catalog;
    Recipes::PendingPacket next;
    auto initial = std::make_unique<MockPacket>("initial");
    auto unsupported = std::make_unique<MockPacket>("unsupported");
    auto added = std::make_unique<MockPacket>("added");
    auto good = std::make_unique<MockPacket>("valid");
    auto replacement = std::make_unique<MockPacket>("unsupported replacement");
    auto clear = std::make_unique<MockPacket>("clear");
    require(recipes.route(Traffic::Unlocks, initial, catalog) == Route::Deferred &&
                recipes.route(Traffic::Directory, unsupported, catalog) == Route::Ready && !catalog,
            "early unlocks waited for the first attempted directory");
    recipes.advance({}, next, catalog);
    require(!next && !catalog, "skipping the first directory retained the early unlocks");
    require(recipes.route(Traffic::Directory, unsupported, catalog) == Route::Ready &&
                recipes.route(Traffic::Unlocks, added, catalog) == Route::Deferred &&
                recipes.route(Traffic::Directory, good, catalog) == Route::Deferred &&
                recipes.route(Traffic::Directory, replacement, catalog) == Route::Deferred &&
                recipes.route(Traffic::Unlocks, clear, catalog) == Route::Deferred,
            "retry admitted a new directory and retained its reentrant traffic");
    recipes.advance({}, next, catalog);
    require(next && next->body() == "valid" && !catalog,
            "the earliest usable directory attempt overtook dependent unlocks");
    const auto published = std::make_shared<const packet_adapters::P2193RecipeCatalog>();
    next.reset();
    recipes.advance(published, next, catalog);
    require(next && next->body() == "initial" && catalog == published,
            "initial unlocks survived both skipped directories");
    next.reset();
    recipes.advance({}, next, catalog);
    require(next && next->body() == "added" && catalog == published,
            "initial unlocks stayed ahead of later additions");
    next.reset();
    recipes.advance({}, next, catalog);
    require(next && next->body() == "unsupported replacement" && catalog == published,
            "post-publication replacement retained its FIFO position");
    next.reset();
    recipes.advance({}, next, catalog);
    require(next && next->body() == "clear" && catalog == published,
            "skipped replacement left the prior directory for the clear");
}

} // namespace

void runInventoryBootstrapTests() {
    testImmediateAndInvalidRoutes();
    testReentrantDrainOrder();
    testPacketBudgetAcrossBatches();
    testBodyBudgetAcrossBatches();
    testRecipeDeliveryOrder();
    testRecipeDrainBudgets();
    testSkippedRecipeDirectories();
}

} // namespace magicstar::tests
