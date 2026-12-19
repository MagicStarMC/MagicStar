#include "MagicStar/PacketAdapters/P2168/P2168CraftingData.h"
#include "MagicStar/PacketAdapters/P2193/P2193CraftingDirectory.h"
#include "MagicStar/Runtime/IngressConnections.h"
#include "MagicStar/Runtime/P2168InventoryBootstrap.h"
#include "MagicStar/Runtime/RecipeDelivery.h"
#include "MagicStar/Runtime/StartGameDelivery.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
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

void testStartGameDelivery() {
    using Send = P2168StartGameSend;
    using Delivery = StartGameDelivery;
    struct Peer {};
    struct Record {
        std::weak_ptr<Peer> peer;
        SessionIdentity identity;
        std::uint64_t sequence{};
        int protocol{};
        bool startGameForwarded{};
        std::uint64_t startGameRuntimeId{};
        std::optional<std::int64_t> startGamePlayerUniqueId;
        std::optional<P2168StartGameIdentity> authenticated_player;
        std::optional<P2168StartGameReservation> pending_start_game;
        std::uint64_t startGameTicket{};
        bool startGameFailed{};
    };
    using Ledger = IngressConnections<Peer, Record>;
    const SessionIdentity identity{"fixture", "same-address"};
    const P2168StartGameIdentity player{42, -7};
    for (int protocol : {2168, 975, 685, 819, 2259}) {
        Ledger ledger;
        auto peer = std::make_shared<Peer>();
        auto bind = [&] {
            auto seq = ledger.bind(peer, {{}, identity, 0, protocol});
            return Ledger::Selection{protocol, seq.value(), peer, identity};
        };
        auto route = bind();
        auto* record = ledger.findUnique(route);
        int calls = 0, closes = 0;
        auto finish = [&](const Ledger::Selection& expected, const P2168StartGameReservation& attempt,
                          Delivery delivery) {
            FinishStartGame(ledger, expected, attempt, delivery, [&] { return ledger.findUnique(expected); },
                            [&](Record&) { ++closes; });
        };
        P2168StartGameReservation first{player};
        require(ReserveStartGame(*record, first) == Send::Reserved, "first publication");
        auto skipped = InvokeStartGame([] { return false; }, [&] { ++calls; return true; });
        finish(route, first, skipped);
        require(!record->pending_start_game && !record->startGameForwarded && !record->startGameFailed &&
                    !calls && !closes, "a skipped send must release without committing or closing");

        P2168StartGameReservation retry{player};
        require(ReserveStartGame(*record, retry) == Send::Reserved && retry.ticket != first.ticket, "retry ticket");
        finish(route, first, Delivery::Failed);
        auto wrongPlayer = retry;
        ++wrongPlayer.player.unique_id;
        finish(route, wrongPlayer, Delivery::Confirmed);
        require(record->pending_start_game && record->pending_start_game->ticket == retry.ticket &&
                    !record->startGameForwarded && !closes, "late or mismatched settlement touched retry");
        const auto sent = InvokeStartGame([&] {
            ++calls;
            P2168StartGameReservation nested{player};
            return ReserveStartGame(*record, nested) == Send::Coalesced && !nested.ticket;
        }, [] { return true; });
        finish(route, retry, sent);
        finish(route, retry, Delivery::Failed);
        P2168StartGameReservation duplicate{player};
        require(calls == 1 && !closes && !record->pending_start_game && record->startGameForwarded &&
                    record->startGameRuntimeId == 42 && record->startGamePlayerUniqueId == -7 &&
                    ReserveStartGame(*record, duplicate) == Send::Coalesced,
                "publish the exact player once, including reentrant sends");

        for (int failure : {0, 1, 2}) {
            require(ledger.eraseExact(route) == IngressGenerationRemoval::LastIdentityBinding, "remove route");
            route = bind();
            record = ledger.findUnique(route);
            P2168StartGameReservation attempt{player};
            require(ReserveStartGame(*record, attempt) == Send::Reserved, "reserve failure");
            const auto outcome = InvokeStartGame([&] {
                ++calls;
                if (failure == 0) throw std::runtime_error("native send threw");
                if (failure == 2) record->authenticated_player = P2168StartGameIdentity{43, -7};
                return true;
            }, [&] { return failure != 1; });
            finish(route, attempt, outcome);
            finish(route, attempt, outcome);
            P2168StartGameReservation again{player};
            require(calls == failure + 2 && closes == failure + 1 && !record->pending_start_game &&
                        !record->startGameForwarded && record->startGameFailed &&
                        ReserveStartGame(*record, again) == Send::Rejected,
                    "uncertain send must not publish, retry or close twice");
        }
        require(ledger.eraseExact(route) == IngressGenerationRemoval::LastIdentityBinding, "remove failed route");
        const auto old = bind();
        P2168StartGameReservation stale{player}, fresh{player};
        require(ReserveStartGame(*ledger.findUnique(old), stale) == Send::Reserved, "old attempt");
        const auto replaced = InvokeStartGame([&] {
            ++calls;
            if (ledger.eraseExact(old) != IngressGenerationRemoval::LastIdentityBinding) return false;
            route = bind();
            record = ledger.findUnique(route);
            return ReserveStartGame(*record, fresh) == Send::Reserved;
        }, [] { return false; });
        finish(old, stale, replaced);
        finish(old, stale, Delivery::Confirmed);
        auto alias = route;
        alias.peer = std::shared_ptr<Peer>(peer.get(), [](Peer*) {});
        finish(alias, fresh, Delivery::Failed);
        require(calls == 5 && closes == 3 && record->pending_start_game && !record->startGameForwarded &&
                    !record->startGameFailed, "a late old owner cannot clear a reused address or ticket");
        record->pending_start_game->cancelled = true;
        finish(route, fresh, Delivery::Confirmed);
        require(!record->pending_start_game && !record->startGameForwarded, "cancelled reservation cannot commit");
        require(ledger.eraseExact(route) == IngressGenerationRemoval::LastIdentityBinding, "remove cancelled route");
        route = bind();
        record = ledger.findUnique(route);
        P2168StartGameReservation overlap{player};
        require(ReserveStartGame(*record, overlap) == Send::Reserved, "reserve before peer collision");
        auto sibling = std::make_shared<Peer>();
        require(ledger.bind(sibling, {{}, identity, 0, 2225}).has_value(), "bind overlapping peer");
        finish(route, overlap, Delivery::Confirmed);
        require(closes == 3 && !record->startGameForwarded && !record->pending_start_game &&
                    record->startGameFailed && !ledger.findPeer(sibling.get())->startGameFailed,
                "an ambiguous identity blocks publication without closing another peer");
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

void testOwnedRegistryRollback() {
    Bootstrap bootstrap;
    Bootstrap::BindingPtr selected;
    const auto binding = std::make_shared<const MockItemBinding>();
    constexpr auto budget = packet_adapters::kP2168InventoryBodyBudget;
    auto first = std::make_unique<MockPacket>(std::string(budget - 1, 'a'));
    auto tail = std::make_unique<MockPacket>("b");
    require(bootstrap.route(Status::Unsupported, first, selected) == Delivery::kDeferred && !first,
            "owned registry did not queue its original FIFO head");
    const auto oldTicket = bootstrap.beginOwnedRegistrySend().value();
    require(!bootstrap.beginOwnedRegistrySend() && !bootstrap.beginRegistrySend(),
            "a second sender entered an owned reservation");
    require(bootstrap.route(Status::Converted, tail, selected) == Delivery::kDeferred && !tail && !selected,
            "a concurrent inventory frame overtook the reserved registry");
    require(std::holds_alternative<Bootstrap::Rejected>(bootstrap.advanceOwnedRegistrySend(oldTicket, binding))
                && std::holds_alternative<Bootstrap::Rejected>(bootstrap.advanceRegistrySend(binding))
                && !bootstrap.markOwnedRegistryNativeCallReturned(oldTicket)
                && !bootstrap.abandonOwnedRegistrySend(oldTicket),
            "an armed-only operation ran before the native call was armed");
    require(bootstrap.abortOwnedRegistrySend(oldTicket) && !bootstrap.abortOwnedRegistrySend(oldTicket)
                && !bootstrap.ready() && !bootstrap.binding(),
            "untouched reservation could not be rolled back exactly once");
    auto excess = std::make_unique<MockPacket>("c");
    require(bootstrap.route(Status::Unsupported, excess, selected) == Delivery::kRejected && excess,
            "rollback reset the byte count");
    for (std::size_t n = 2; n < 512; ++n) {
        auto slot = std::make_unique<MockPacket>();
        require(bootstrap.route(Status::Unsupported, slot, selected) == Delivery::kDeferred && !slot,
                "rollback corrupted the packet budget");
    }
    auto empty = std::make_unique<MockPacket>();
    require(bootstrap.route(Status::Unsupported, empty, selected) == Delivery::kRejected && empty,
            "rollback reset the packet count");

    // Same exact connection snapshot; only the ticket distinguishes these attempts.
    const auto ticket = bootstrap.beginOwnedRegistrySend().value();
    require(!bootstrap.abortOwnedRegistrySend(oldTicket) && oldTicket != ticket
                && !bootstrap.markOwnedRegistryNativeCallStarted(oldTicket),
            "late cancellation or arm touched a newer reservation on the same connection");
    require(bootstrap.markOwnedRegistryNativeCallStarted(ticket)
                && !bootstrap.markOwnedRegistryNativeCallStarted(ticket)
                && !bootstrap.abortOwnedRegistrySend(ticket)
                && !bootstrap.abandonOwnedRegistrySend(oldTicket)
                && !bootstrap.markOwnedRegistryNativeCallReturned(oldTicket)
                && std::holds_alternative<Bootstrap::Rejected>(bootstrap.advanceOwnedRegistrySend(ticket, binding)),
            "an armed attempt could roll back, or drain before the native call returned");
    require(!bootstrap.isOwnedRegistryDraining(ticket) && bootstrap.markOwnedRegistryNativeCallReturned(ticket)
                && bootstrap.isOwnedRegistryDraining(ticket) && !bootstrap.isOwnedRegistryDraining(oldTicket)
                && std::holds_alternative<Bootstrap::Rejected>(bootstrap.advanceOwnedRegistrySend(oldTicket, binding))
                && std::holds_alternative<Bootstrap::Rejected>(bootstrap.advanceOwnedRegistrySend(ticket, {})),
            "a stale ticket or null binding was allowed to drain");
    const auto batch = std::get<Bootstrap::Batch>(bootstrap.advanceOwnedRegistrySend(ticket, binding));
    require(batch.size() == 512 && batch[0]->bytes.size() == budget - 1 && batch[0]->bytes.front() == 'a' &&
                batch[1]->bytes == "b" && batch[2]->bytes.empty() && !bootstrap.ready() && !bootstrap.binding(),
            "rollback altered FIFO bytes/order or exposed binding during drain");
    require(!bootstrap.abortOwnedRegistrySend(ticket)
                && bootstrap.route(Status::Unsupported, empty, selected) == Delivery::kRejected
                && std::holds_alternative<Bootstrap::Published>(bootstrap.advanceOwnedRegistrySend(ticket, binding))
                && bootstrap.ready() && bootstrap.binding() == binding && !bootstrap.isOwnedRegistryDraining(ticket)
                && !bootstrap.abandonOwnedRegistrySend(ticket) && !bootstrap.beginOwnedRegistrySend(),
            "publication lost limits or an abandoned transition reached a sent registry");
}

void testOwnedRegistryAbandon() {
    struct TrackedPacket {
        std::shared_ptr<int> lifetime;
        std::string_view body() const noexcept { return "test"; }
    };
    using TrackedBootstrap = P2168InventoryBootstrap<TrackedPacket, MockItemBinding>;
    const auto binding = std::make_shared<const MockItemBinding>();

    for (const bool takeBatch : {false, true}) {
        TrackedBootstrap bootstrap;
        TrackedBootstrap::BindingPtr selected;
        const auto queue = [&] {
            auto lifetime = std::make_shared<int>(0);
            std::weak_ptr<int> weak = lifetime;
            auto packet = std::make_unique<TrackedPacket>(std::move(lifetime));
            require(bootstrap.route(Status::Unsupported, packet, selected) == Delivery::kDeferred && !packet,
                    "abandon fixture failed to queue an inventory frame");
            return weak;
        };

        // Take and safely cancel one reservation before the fake native call.
        const auto stale = bootstrap.beginOwnedRegistrySend().value();
        require(bootstrap.abortOwnedRegistrySend(stale), "abandon fixture pre-call rollback failed");
        const auto ticket = bootstrap.beginOwnedRegistrySend().value();
        require(bootstrap.markOwnedRegistryNativeCallStarted(ticket), "abandon fixture could not arm native call");
        const auto first = queue();
        TrackedBootstrap::Batch detached;
        if (takeBatch) {
            require(bootstrap.markOwnedRegistryNativeCallReturned(ticket), "abandon fixture native send returned");
            detached = std::get<TrackedBootstrap::Batch>(bootstrap.advanceOwnedRegistrySend(ticket, binding));
            require(detached.size() == 1 && !first.expired(), "first batch lost caller ownership");
        }
        const auto pending = queue(); // Native reentrancy, including while a batch belongs to caller.
        require(!bootstrap.abandonOwnedRegistrySend(stale) && !pending.expired(),
                "stale abandon changed a newer attempt's packet ownership");
        require(!bootstrap.abortOwnedRegistrySend(ticket), "possibly invoked native send became replayable");
        // takeBatch=false models unknown native outcome/throw; true models failure in batch drain.
        require(bootstrap.abandonOwnedRegistrySend(ticket) && pending.expired()
                    && first.expired() == !takeBatch && !bootstrap.isOwnedRegistryDraining(ticket)
                    && !bootstrap.ready() && !bootstrap.binding(),
                "abandon left retained packets or reclaimed a caller-owned batch");
        detached.clear();
        require(first.expired(), "dropped detached caller batch remained retained");

        auto following = std::make_unique<TrackedPacket>();
        require(bootstrap.route(Status::Converted, following, selected) == Delivery::kRejected && following && !selected
                    && !bootstrap.abortOwnedRegistrySend(ticket) && !bootstrap.abandonOwnedRegistrySend(ticket)
                    && !bootstrap.markOwnedRegistryNativeCallStarted(ticket)
                    && !bootstrap.markOwnedRegistryNativeCallReturned(ticket)
                    && !bootstrap.beginOwnedRegistrySend() && !bootstrap.beginRegistrySend()
                    && std::holds_alternative<TrackedBootstrap::Rejected>(bootstrap.advanceOwnedRegistrySend(ticket, binding))
                    && std::holds_alternative<TrackedBootstrap::Rejected>(bootstrap.advanceRegistrySend(binding)),
                "abandoned reservation was revived or routed another packet");
    }

    TrackedBootstrap legacy;
    require(legacy.beginRegistrySend()
                && !legacy.abandonOwnedRegistrySend(static_cast<TrackedBootstrap::RegistrySendTicket>(1))
                && std::holds_alternative<TrackedBootstrap::Published>(legacy.advanceRegistrySend(binding)),
            "owned abandon affected the separate legacy publication path");
}

void testOwnedRegistryConnectionGeneration() {
    struct Peer {};
    struct Record {
        std::weak_ptr<Peer> peer;
        std::uint64_t sequence = 0;
        int protocol = 898;
        SessionIdentity identity;
        Bootstrap bootstrap;
    };
    using Ledger = IngressConnections<Peer, Record>;
    Ledger ledger;
    auto peer = std::make_shared<Peer>();
    const SessionIdentity identity{"raknet:synthetic", "raknet:42"};
    const auto bind = [&] {
        Record record;
        record.identity = identity;
        return Ledger::Selection{898, ledger.bind(peer, std::move(record)).value(), peer, identity};
    };
    const auto oldRoute = bind();
    auto& oldBootstrap = ledger.findUnique(oldRoute)->bootstrap;
    const auto oldTicket = oldBootstrap.beginOwnedRegistrySend().value();
    require(oldBootstrap.markOwnedRegistryNativeCallStarted(oldTicket)
                && ledger.eraseExact(oldRoute) == IngressGenerationRemoval::LastIdentityBinding,
            "old native attempt did not retire before generation reuse");
    const auto newRoute = bind();
    auto& newBootstrap = ledger.findUnique(newRoute)->bootstrap;
    const auto newTicket = newBootstrap.beginOwnedRegistrySend().value();
    require(oldTicket == newTicket && newBootstrap.markOwnedRegistryNativeCallStarted(newTicket),
            "generation fixture didn't exercise reuse of the numeric ticket");
    const auto abandon = [&](const Ledger::Selection& route, Bootstrap::RegistrySendTicket ticket) {
        auto* record = ledger.findUnique(route);
        return record && record->bootstrap.abandonOwnedRegistrySend(ticket);
    };
    require(!abandon(oldRoute, oldTicket) && abandon(newRoute, newTicket),
            "late cleanup affected a different ingress generation using the same numeric ticket");
}

void testKnownBadInitialOwnedRegistry() {
    struct TrackedPacket {
        std::string bytes;
        std::shared_ptr<const int> lease;
        std::string_view body() const noexcept { return bytes; }
    };
    using Tracked = P2168InventoryBootstrap<TrackedPacket, MockItemBinding>;
    Tracked bootstrap;
    Tracked::BindingPtr selected;
    auto marker = std::make_shared<const int>(0);
    std::weak_ptr<const int> retained = marker;
    auto packet = std::make_unique<TrackedPacket>(TrackedPacket{
        std::string(packet_adapters::kP2168InventoryBodyBudget, 'x'), std::move(marker)});
    require(bootstrap.route(Status::Unsupported, packet, selected) == Delivery::kDeferred &&
                !packet && !retained.expired(), "initial registry must own the queued packet and credits");
    auto inOverflow = std::make_unique<TrackedPacket>(TrackedPacket{"over", {}});
    require(bootstrap.route(Status::Unsupported, inOverflow, selected) == Delivery::kRejected &&
                inOverflow && !bootstrap.registryAbandoned(), "budget failure alone does not abandon the registry");
    const auto reserved = bootstrap.beginOwnedRegistrySend().value();
    require(!bootstrap.failPendingRegistry() && !retained.expired() &&
                bootstrap.abortOwnedRegistrySend(reserved) && !retained.expired(),
            "a rejected competing directory cannot take a reserved ticket, and no-call abort retains FIFO");
    require(bootstrap.failPendingRegistry() && bootstrap.registryAbandoned() && retained.expired() &&
                !bootstrap.ready() && !bootstrap.binding(),
            "known invalid directory only in Pending releases the entire queue");
    require(!bootstrap.failPendingRegistry() && !bootstrap.beginOwnedRegistrySend() &&
                !bootstrap.beginRegistrySend() &&
                bootstrap.route(Status::Converted, inOverflow, selected) == Delivery::kRejected && inOverflow,
            "abandoned attempts cannot enqueue, publish or retry");
    Tracked live;
    auto binding = std::make_shared<const MockItemBinding>();
    const auto ticket = live.beginOwnedRegistrySend().value();
    require(!live.failPendingRegistry() && live.markOwnedRegistryNativeCallStarted(ticket) &&
                !live.failPendingRegistry() && live.markOwnedRegistryNativeCallReturned(ticket) &&
                !live.failPendingRegistry() &&
                std::holds_alternative<Tracked::Published>(live.advanceOwnedRegistrySend(ticket, binding)) &&
                !live.failPendingRegistry() && live.binding() == binding && !live.registryAbandoned(),
            "bad reentry cannot touch Reserved, Started, Draining or Sent");
    Tracked legacy;
    require(legacy.beginRegistrySend() && !legacy.failPendingRegistry() &&
                std::holds_alternative<Tracked::Published>(legacy.advanceRegistrySend(binding)),
            "new Pending-only failure cannot interrupt a legacy sender");
}

void testKnownBadInitialRegistryGeneration() {
    struct Peer {};
    struct Record {
        std::weak_ptr<Peer> peer;
        std::uint64_t sequence = 0;
        int protocol = 819;
        SessionIdentity identity;
        Bootstrap bootstrap;
    };
    using Ledger = IngressConnections<Peer, Record>;
    Ledger ledger;
    auto peer = std::make_shared<Peer>();
    const SessionIdentity identity{"raknet:synthetic", "raknet:42"};
    const auto bind = [&] {
        Record record;
        record.identity = identity;
        return Ledger::Selection{819, ledger.bind(peer, std::move(record)).value(), peer, identity};
    };
    const auto oldRoute = bind();
    require(ledger.eraseExact(oldRoute) == IngressGenerationRemoval::LastIdentityBinding,
            "old fixture did not retire before visible identifier reuse");
    const auto replacement = bind();
    const auto fail = [&](const Ledger::Selection& expected) {
        auto* record = ledger.findUnique(expected);
        return record && record->bootstrap.failPendingRegistry();
    };
    require(!fail(oldRoute) && !ledger.findUnique(replacement)->bootstrap.registryAbandoned(),
            "a deterministic frame failure from a retired ingress cannot abandon a successor on the same identifier");
    require(fail(replacement) && ledger.findUnique(replacement)->bootstrap.registryAbandoned(),
            "verified current 819 Pending generation can be failed by its own codec result");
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

using OwnedRecipes = RecipeDelivery<MockPacket, packet_adapters::P2168RecipeCatalog>;
using OwnedStep = std::optional<OwnedRecipes::OwnedRecipeSend>;

OwnedRecipes::OwnedPacket ownedRecipeBody(std::string name) {
    return std::make_shared<const MockPacket>(MockPacket{std::move(name)});
}

OwnedRecipes::Catalog ownedRecipeCatalog(const char* name) {
    auto result = std::make_shared<packet_adapters::P2168RecipeCatalog>();
    require(result->Insert(name), "synthetic directory can publish a single name");
    return result;
}

void testOwnedRecipeOrderAndUnstartedRetry() {
    OwnedRecipes recipes;
    OwnedStep next;
    constexpr auto generation = 522;
    constexpr auto directory = RecipeTraffic::Directory;
    constexpr auto unlocks = RecipeTraffic::Unlocks;

    const auto early = ownedRecipeBody("early unlock");
    const auto first = ownedRecipeBody("first directory");
    const auto replacement = ownedRecipeBody("replacement");
    require(recipes.routeOwned(generation, unlocks, early, next) == RecipeRoute::Deferred && !next,
            "owned early unlock stays in the queue");
    require(recipes.routeOwned(generation, directory, first, next) == RecipeRoute::Ready &&
                next && next->packet == first && !next->catalog, "first directory may pass early unlocks");
    const auto original = next->ticket;
    require(recipes.routeOwned(generation, directory, replacement, next) == RecipeRoute::Deferred && !next,
            "reentry does not steal the active directory");
    require(!recipes.skipOwnedUnlockBeforeCall(original, next), "an invalid directory cannot be skipped");
    require(recipes.cancelOwnedBeforeCall(original), "unstarted directory can stay escrowed");
    const auto after = ownedRecipeBody("later unlock");
    require(recipes.routeOwned(generation, unlocks, after, next) == RecipeRoute::Ready &&
               next && next->packet == first && next->ticket != original && !next->catalog,
            "new arrival cannot overtake the exact previously escrowed directory");
    const auto current = next->ticket;
    require(!recipes.abandonOwned(original) && !recipes.markOwnedCallReturned(current), "old and unstarted tickets fail");
    require(recipes.routeOwned(generation + 1U, directory, replacement, next) == RecipeRoute::Rejected &&
                !next && recipes.markOwnedCallStarted(current), "wrong generation cannot change the active ticket");
    const auto one = ownedRecipeCatalog("one");
    require(!recipes.commitOwned(current, one, next) && !next && !recipes.ownedLastCommittedCatalog() &&
                !recipes.cancelOwnedBeforeCall(current), "arming is neither commit nor reversible cancellation");
    require(recipes.markOwnedCallReturned(current) && recipes.commitOwned(current, one, next) &&
                next && next->packet == early && next->catalog == one, "native return permits first publication with FIFO tail");
    require(!recipes.abandonOwned(current), "completed prefix is removed and not replayed");
    const auto earlyTicket = next->ticket;
    require(recipes.cancelOwnedBeforeCall(earlyTicket), "unstarted dequeued frame remains escrowed");
    require(recipes.routeOwned(generation, unlocks, ownedRecipeBody("reentered"), next) == RecipeRoute::Ready &&
                next && next->packet == early && next->ticket != earlyTicket && next->catalog == one,
            "resuming after sent prefix retries only the unsent head, preserving original order");
    const auto retryTicket = next->ticket;
    require(!recipes.skipOwnedUnlockBeforeCall(earlyTicket, next) &&
                recipes.skipOwnedUnlockBeforeCall(retryTicket, next) &&
                next && next->packet == replacement && next->catalog == one,
            "only exact invalid unstarted unlock can be skipped, with previous catalog retained");
    const auto secondTicket = next->ticket;
    const auto two = ownedRecipeCatalog("two");
    require(recipes.markOwnedCallStarted(secondTicket) && recipes.markOwnedCallReturned(secondTicket) &&
                recipes.commitOwned(secondTicket, two, next) && next && next->packet == after &&
                next->catalog == two, "replacement follows the early unlock, newer unlock sees its new catalog");
    const auto afterTicket = next->ticket;
    require(recipes.markOwnedCallStarted(afterTicket) && recipes.markOwnedCallReturned(afterTicket) &&
                recipes.commitOwned(afterTicket, {}, next) && next && next->packet->body() == "reentered" &&
                next->catalog == two, "ordinary reentry enqueues after older frames");
    const auto reentered = next->ticket;
    require(recipes.markOwnedCallStarted(reentered) && recipes.markOwnedCallReturned(reentered) &&
                recipes.commitOwned(reentered, {}, next) && !next, "queue drains in one authoritative sequence");
    auto legacy = std::make_unique<MockPacket>("wrong mode");
    OwnedRecipes::Catalog legacyCatalog;
    require(recipes.route(directory, legacy, legacyCatalog) == RecipeRoute::Rejected && legacy,
            "legacy sends cannot interleave with owned sends");
    recipes.advance(one, legacy, legacyCatalog);
    require(recipes.ownedLastCommittedCatalog() == two, "legacy publication cannot overwrite the owned directory");
}

void testOwnedRecipeInvalidAndNativeFailures() {
    constexpr auto directory = RecipeTraffic::Directory;
    constexpr auto unlocks = RecipeTraffic::Unlocks;

    const auto run = [&](bool throws, bool replaces) {
        OwnedRecipes old;
        OwnedRecipes newGeneration;
        OwnedRecipes* live = &old;
        OwnedStep next, newLease;
        const auto firstCatalog = ownedRecipeCatalog("first");
        const auto candidate = ownedRecipeCatalog("candidate");
        require(old.routeOwned(160, directory, ownedRecipeBody("first"), next) == RecipeRoute::Ready && next,
                "old generation can publish its first native directory");
        auto first = next->ticket;
        require(old.markOwnedCallStarted(first) && old.markOwnedCallReturned(first) &&
                    old.commitOwned(first, firstCatalog, next), "completed native first directory");
        require(old.routeOwned(160, directory, ownedRecipeBody("candidate"), next) == RecipeRoute::Ready && next,
                "old generation can reserve its next directory");
        const auto oldTicket = next->ticket;
        require(old.routeOwned(160, unlocks, ownedRecipeBody("old tail"), next) == RecipeRoute::Deferred,
                "native callback may enqueue an old tail");
        require(live == &old, "native peer must match at the final pre-call witness");
        if (!old.markOwnedCallStarted(oldTicket)) throw std::runtime_error("invalid recipe call ticket");
        try {
            // Simulated origin immediately after mark; no fallible probe in between.
            if (replaces) {
                live = &newGeneration;
                require(newGeneration.routeOwned(161, directory, ownedRecipeBody("fresh"), newLease) ==
                            RecipeRoute::Ready && newLease, "same visible address can have an independent peer");
            }
            if (throws) throw 1;
            require(live != &old, "native replacement prevents a return receipt on the old owner");
        } catch (int) {}
        require(!old.skipOwnedUnlockBeforeCall(oldTicket, next) && old.abandonOwned(oldTicket) &&
                    old.ownedLastCommittedCatalog() == firstCatalog, "possible native effect invalidates only this new lane state");
        require(!old.markOwnedCallReturned(oldTicket) && !old.commitOwned(oldTicket, candidate, next) &&
                    old.routeOwned(160, directory, ownedRecipeBody("must not retry"), next) == RecipeRoute::Rejected,
                "throw or replacement cannot publish or replay any part of the old tail");
        if (replaces) {
            require(newLease && newLease->ticket.number == first.number && !newGeneration.abandonOwned(first) &&
                        !newGeneration.cancelOwnedBeforeCall(oldTicket), "wrong generation cannot cancel or poison replacement");
            const auto future = newLease->ticket;
            require(newGeneration.markOwnedCallStarted(future) && newGeneration.markOwnedCallReturned(future) &&
                        newGeneration.commitOwned(future, candidate, newLease) &&
                        newGeneration.ownedLastCommittedCatalog() == candidate, "replacement completes its own recipe state");
        }
        old.close();
        require(!old.ownedLastCommittedCatalog(), "genuine close can release prior catalog after quarantine");
    };
    run(true, false);
    run(false, true);
    run(true, true);

    OwnedRecipes invalid;
    OwnedStep bad;
    require(invalid.routeOwned(161, directory, ownedRecipeBody("bad directory"), bad) == RecipeRoute::Ready && bad,
            "bad directory is only detected later by the codec");
    const auto reserved = bad->ticket;
    require(!invalid.skipOwnedUnlockBeforeCall(reserved, bad) && invalid.abandonOwned(reserved) &&
                invalid.routeOwned(161, directory, ownedRecipeBody("replacement"), bad) == RecipeRoute::Rejected,
            "known invalid directory never enters an infinite no-call retry or lets future dependents run");
}

void testOwnedRecipeDrainBudgets() {
    constexpr auto directory = RecipeTraffic::Directory;
    constexpr auto unlocks = RecipeTraffic::Unlocks;
    for (bool byteLimit : {false, true}) {
        OwnedRecipes q;
        OwnedStep next;
        const auto count = byteLimit ? 1U : 512U;
        const auto bytes = byteLimit ? packet_adapters::kP2225InventoryBodyBudget : 1U;
        const auto pending = ownedRecipeBody(std::string(bytes, 'x'));
        for (unsigned index = 0; index < count; ++index)
            require(q.routeOwned(162, unlocks, pending, next) == RecipeRoute::Deferred && !next,
                    "defer early unlock within original budget");
        require(q.routeOwned(162, directory, ownedRecipeBody("initial"), next) == RecipeRoute::Ready && next,
                "the first directory can be reserved while early queue is full");
        const auto dir = next->ticket;
        const auto first = ownedRecipeCatalog("first");
        require(q.markOwnedCallStarted(dir) && q.markOwnedCallReturned(dir) && q.commitOwned(dir, first, next) &&
                    next && q.cancelOwnedBeforeCall(next->ticket), "popped head escrow survives unstarted yield");
        require(q.routeOwned(162, unlocks, ownedRecipeBody("over budget"), next) == RecipeRoute::Rejected &&
                    !next && q.ownedLastCommittedCatalog() == first, "head removal and cancel do not release drain credits");
    }
}

} // namespace

void runInventoryBootstrapTests() {
    testStartGameDelivery();
    testImmediateAndInvalidRoutes();
    testReentrantDrainOrder();
    testPacketBudgetAcrossBatches();
    testBodyBudgetAcrossBatches();
    testOwnedRegistryRollback();
    testOwnedRegistryAbandon();
    testOwnedRegistryConnectionGeneration();
    testKnownBadInitialOwnedRegistry();
    testKnownBadInitialRegistryGeneration();
    testRecipeDeliveryOrder();
    testRecipeDrainBudgets();
    testSkippedRecipeDirectories();
    testOwnedRecipeOrderAndUnstartedRetry();
    testOwnedRecipeInvalidAndNativeFailures();
    testOwnedRecipeDrainBudgets();
}

} // namespace magicstar::tests
