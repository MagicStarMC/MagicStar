#include "MagicStar/Runtime/P2193WorldSendBarrier.h"
#include "MagicStar/Runtime/P2193DeferredWorldBodies.h"
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <type_traits>

using namespace magicstar;
using namespace magicstar::packet_adapters;
struct MockPeer {};
using Barrier = p2193_offline::WorldSendBarrier<MockPeer>;
using Result = Barrier::Result;
using Completion = Barrier::Completion;
using Disposition = P2193WorldSendDisposition;
static_assert(!std::is_copy_constructible_v<Barrier> && !std::is_move_constructible_v<Barrier>);
static_assert(!std::is_copy_assignable_v<Barrier> && !std::is_move_assignable_v<Barrier>);
void check(bool ok, std::string_view what) {
    if (!ok) { std::cerr << "FAIL " << what << '\n'; std::exit(1); }
}
std::optional<std::string> fixtureDigest(std::string_view body) {
    std::size_t offset = 0;
    const auto count = wire::readVarUInt<std::uint32_t>(body, offset);
    if (count == detail::kP2193SourceItemCount) return std::string(detail::kP2193CanonicalSourceItemsSha256);
    if (count == detail::kP2193ItemOrder.size()) return std::string(detail::kP2193TargetItemsSha256);
    return std::nullopt;
}
P2193WorldPublication::Binding fixtureBinding() {
    static const auto binding = [] {
        std::string source;
        wire::appendVarUInt32(source, detail::kP2193SourceItemCount);
        const auto appendEntry = [&](std::int16_t id) {
            const auto name = "minecraft:fixture_" + std::to_string(id);
            wire::appendVarUInt32(source, static_cast<std::uint32_t>(name.size()));
            source += name;
            const auto bits = static_cast<std::uint16_t>(id);
            source.push_back(static_cast<char>(bits & 0xffU));
            source.push_back(static_cast<char>(bits >> 8));
            source.append("\0\0\x0a\0\0", 5);
        };
        for (auto id : detail::kP2193ItemOrder) appendEntry(id);
        for (auto id : std::array<std::int16_t, 4>{791, -1248, -1251, -1247}) appendEntry(id);
        P2193PreparedItemRegistry registry;
        check(PrepareP2193ItemRegistry(source, fixtureDigest, registry) == ItemRegistryStatus::Converted &&
              registry.binding && registry.binding->ToTargetItemId(883) == 882,
              "get a genuine binding object through the existing pure test fixture factory");
        return registry.binding;
    }();
    return binding;
}
struct Stand {
    P2193WorldPublication world;
    Barrier barrier;
    Barrier::Stamp owner{2193, 10, std::make_shared<MockPeer>(), {"raknet:1", "fixture#7"}};
    Barrier::Stamp live = owner;
    unsigned invocations = 0;
    P2193PreparedWorldPayload starter{Disposition::Forward, {}, 42};
    P2193PreparedWorldPayload registry{Disposition::Forward, {}, {}, fixtureBinding()};
    P2193PreparedWorldPayload simple{Disposition::Forward};
    Barrier::Reservation reserve(unsigned id, const P2193PreparedWorldPayload& payload, bool packs = true) {
        const auto route = DescribeP2193WorldPacket(id);
        return barrier.reserve(world, owner, route, packs, world.select(route, packs), payload);
    }
    template<typename Callback>
    Completion send(Barrier::Ticket ticket, Callback callback) {
        if (!barrier.markInvoked(world, owner, ticket, live)) {
            (void)barrier.cancelBeforeOrigin(world, owner, ticket);
            return Completion::NoMatch;
        }
        try { ++invocations; callback(); }
        catch (...) {
            check(barrier.abandonPossibleOrigin(world, owner, ticket), "throw only abandons exact attempted slot");
            return Completion::Uncertain;
        }
        return barrier.completeAfterReturn(world, owner, ticket, live, true);
    }
    Barrier::Ticket requireReserve(unsigned id, const P2193PreparedWorldPayload& payload) {
        const auto reserved = reserve(id, payload);
        check(reserved.result == Result::Reserved && reserved.ticket, "expected exactly one reservation");
        return *reserved.ticket;
    }
    void publishThroughBiomes() {
        check(send(requireReserve(11, starter), [] {}) == Completion::Committed, "initial game");
        check(send(requireReserve(162, registry), [] {}) == Completion::Committed, "initial directory");
        check(send(requireReserve(122, simple), [] {}) == Completion::Committed, "initial biomes");
    }
};

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--baseline-red") {
        Stand s;
        const auto route = DescribeP2193WorldPacket(11);
        check(s.world.commit(route, true, s.world.select(route, true), s.starter) == Disposition::Forward,
              "baseline native dispatcher commits during prepare");
        check(!s.world.startGameForwarded(), "baseline exposes StartGame before original native call");
    }
    {
        Stand s;
        check(s.reserve(11, s.starter, false).result == Result::Reject, "pack stack prerequisite");
        check(s.reserve(162, s.registry).result == Result::Reject, "directory cannot precede StartGame");
        const auto ticket = s.requireReserve(11, s.starter);
        check(!s.world.startGameForwarded() && !s.barrier.pendingView(s.world, s.owner, ticket, s.live),
              "reservation not published and not visible to callbacks");
        check(s.send(ticket, [&] {
            auto pending = s.barrier.pendingView(s.world, s.owner, ticket, s.live);
            check(pending && pending->payload == P2193WorldPayload::StartGame && pending->runtimeId == 42 &&
                  s.world.startGameRuntimeId() == 0 && !s.world.startGameForwarded(),
                  "synchronous capability is exact pending metadata, not committed runtime");
            check(s.reserve(11, s.starter).result == Result::Coalesced &&
                  s.reserve(162, s.registry).result == Result::Defer,
                  "coalesce duplicate; defer dependent child without native dispatch");
            check(!s.barrier.cancelBeforeOrigin(s.world, s.owner, ticket),
                  "an invoked ticket cannot be treated as uncalled");
        }) == Completion::Committed && s.world.startGameRuntimeId() == 42 && s.invocations == 1,
              "publish game only after exact native return");
        check(!s.barrier.pendingView(s.world, s.owner, ticket, s.live) &&
              s.reserve(11, s.starter).result == Result::Reject, "no leftover capability or duplicate StartGame");
    }
    {
        Stand s;
        const auto first = s.requireReserve(11, s.starter);
        check(s.barrier.completeAfterReturn(s.world, s.owner, first, s.live, true) == Completion::NoMatch &&
              !s.world.startGameForwarded(), "skip original cannot falsely complete");
        ++s.live.sequence;
        check(s.send(first, [] {}) == Completion::NoMatch && s.invocations == 0 && !s.world.startGameForwarded(),
              "stale before origin cancels without sending or advancing");
        s.live = s.owner;
        const auto next = s.requireReserve(11, s.starter);
        check(!s.barrier.markInvoked(s.world, s.owner, first, s.live) &&
              s.send(next, [] {}) == Completion::Committed, "old ticket does not consume same-generation retry");
    }
    {
        Stand s;
        const auto ticket = s.requireReserve(11, s.starter);
        check(s.send(ticket, [] { throw std::runtime_error("native return uncertain"); }) == Completion::Uncertain &&
              s.invocations == 1 && !s.world.startGameForwarded() && s.reserve(11, s.starter).result == Result::Reject,
              "throw does not publish or replay possible prefix");
    }
    {
        Stand s;
        const auto ticket = s.requireReserve(11, s.starter);
        Stand fresh;
        ++fresh.owner.sequence;
        fresh.live = fresh.owner;
        const auto freshTicket = fresh.requireReserve(11, fresh.starter);
        check(s.send(ticket, [&] {
              s.live = fresh.owner;
              check(!s.barrier.pendingView(s.world, s.owner, ticket, s.live),
                    "old capability not available at same address for successor");
              check(!fresh.barrier.cancelBeforeOrigin(fresh.world, s.owner, ticket),
                    "numeric ticket reuse cannot cancel fresh generation");
            }) == Completion::Uncertain && !s.world.startGameForwarded() && !fresh.world.startGameForwarded() &&
            fresh.send(freshTicket, [] {}) == Completion::Committed && fresh.world.startGameForwarded(),
              "replacement is untouched and can complete independently");
    }
    {
        Stand s;
        const auto t = s.requireReserve(11, s.starter);
        Stand otherWorld;
        otherWorld.live = otherWorld.owner = s.owner;
        const auto otherTicket = otherWorld.requireReserve(11, otherWorld.starter);
        check(!otherWorld.barrier.cancelBeforeOrigin(otherWorld.world, otherWorld.owner, t) &&
              otherWorld.send(otherTicket, [] {}) == Completion::Committed,
              "same stamp and serial do not transfer tickets between worlds or issuers");
        // Same raw peer pointer but a distinct owner control block.
        s.live.peer = std::shared_ptr<MockPeer>(s.owner.peer.get(), [](MockPeer*) {});
        check(s.send(t, [] {}) == Completion::NoMatch && s.invocations == 0, "pointer equality is insufficient");
    }
    {
        Stand s;
        check(s.send(s.requireReserve(11, s.starter), [] {}) == Completion::Committed, "setup for registry");
        auto registryTicket = s.requireReserve(162, s.registry);
        check(s.send(registryTicket, [&] {
            check(!s.world.itemBinding() && s.reserve(122, s.simple).result == Result::Defer,
                  "directory binding is not ready during native send; defer biomes");
        }) == Completion::Committed && s.world.itemBinding() == s.registry.itemRegistry,
            "publish exact binding after return");
        auto biomeTicket = s.requireReserve(122, s.simple);
        check(s.send(biomeTicket, [&] {
            check(!s.world.biomesForwarded() && s.reserve(2, s.simple).result == Result::Defer,
                  "spawn waits instead of seeing uncommitted biomes");
        }) == Completion::Committed && s.world.biomesForwarded(),
            "publish biomes after return");
    }
    {
        Stand s;
        s.publishThroughBiomes();
        const auto t = s.requireReserve(2, s.simple);
        check(s.send(t, [&] {
            check(!s.world.spawnForwarded() && s.reserve(2, s.simple).result == Result::Coalesced,
                  "reentrant spawn does not release gameplay or send twice");
        }) == Completion::Committed && s.world.spawnForwarded(), "spawn published only after return");
    }
    {
        Stand s;
        s.publishThroughBiomes();
        const auto t = s.requireReserve(2, s.simple);
        check(s.send(t, [&] { s.live.peer.reset(); }) == Completion::Uncertain &&
              !s.world.spawnForwarded() && s.world.biomesForwarded(),
              "stale spawn keeps earlier committed world milestones and does not advance");
    }
    {
        std::optional<Stand> stable;
        auto& first = stable.emplace();
        const auto stale = first.requireReserve(11, first.starter);
        const auto address = &first.world;
        auto& second = stable.emplace();
        check(address == &second.world, "fixture reconstructs another world at the same address");
        const auto fresh = second.requireReserve(11, second.starter);
        check(!second.barrier.markInvoked(second.world, second.owner, stale, second.live) &&
              !second.barrier.cancelBeforeOrigin(second.world, second.owner, stale),
              "a previous barrier's ticket cannot select a new issuer at the same address");
        check(second.send(fresh, []{}) == Completion::Committed,
              "only the fresh ticket advances the replacement barrier");
    }
    for (const bool childThrows : {false, true}) {
        using Queue = p2193_offline::DeferredWorldBodies;
        using Kind = Queue::Kind;
        using Insert = Queue::Insert;
        Stand s;
        const Queue::Scope scope{3, 5, 6, s.owner.sequence, 8};
        Queue q(scope);
        const auto ticket = s.requireReserve(11, s.starter);
        const auto reservation = q.reserve(1, scope);
        check(reservation.has_value(), "queue reserve tied to one absolute parent");
        const auto& root = *reservation;
        check(s.send(ticket, [&] {
            check(q.markParentInvoked(root, scope) &&
                  q.defer(root, scope, Kind::ItemRegistry, "item directory") == Insert::Accepted &&
                  !q.take(root, scope) && !s.world.startGameForwarded(),
                  "an actual simulated parent may defer but cannot expose optimistic state");
        }) == Completion::Committed && q.parentCommittedAfterReturn(root, scope),
              "world and queue commit only after exact parent return");
        const auto registry = q.take(root, scope);
        check(registry && registry->kind == Kind::ItemRegistry && registry->body == "item directory",
              "registry now drains in order from its own body");
        const auto child = s.requireReserve(162, s.registry);
        const auto result = s.send(child, [&] {
            check(q.markChildInvoked(registry->receipt, scope) &&
                  q.defer(root, scope, Kind::Biomes, "biomes") == Insert::Accepted &&
                  !s.world.itemBinding() && !q.take(root, scope),
                  "child uses the root budget and cannot expose optimistic directory or take a grandchild");
            if (childThrows) throw std::runtime_error("simulated writer error");
        });
        if (childThrows) {
            check(result == Completion::Uncertain && q.abandonPossibleChild(registry->receipt) &&
                  !q.take(root, scope) && !q.reserve(2, scope) &&
                  s.world.startGameForwarded() && !s.world.itemBinding() && !s.world.spawnForwarded(),
                  "possible child failure retires exactly that FIFO and keeps confirmed world prefix");
            continue;
        }
        check(result == Completion::Committed && s.world.itemBinding() &&
              q.childReturned(registry->receipt, scope) == Queue::Complete::FinishedPrefix,
              "normal exact child return commits the world before acknowledging ordered drain");
        const auto biomes = q.take(root, scope);
        check(biomes && biomes->kind == Kind::Biomes && biomes->body == "biomes", "biomes remain ordered");
        check(s.send(s.requireReserve(122, s.simple), [&] {
            check(q.markChildInvoked(biomes->receipt, scope) &&
                  q.defer(root, scope, Kind::InitialSpawn, "initial spawn") == Insert::Accepted &&
                  !s.world.biomesForwarded() && !s.world.spawnForwarded(),
                  "biomes callback does not advance this client's spawn");
        }) == Completion::Committed &&
              q.childReturned(biomes->receipt, scope) == Queue::Complete::FinishedPrefix,
              "exact biomes return commits before the next packet");
        const auto spawn = q.take(root, scope);
        check(spawn && spawn->kind == Kind::InitialSpawn && spawn->body == "initial spawn",
              "spawn remains ordered");
        check(s.send(s.requireReserve(2, s.simple), [&] {
            check(q.markChildInvoked(spawn->receipt, scope) && !s.world.spawnForwarded(),
                  "gameplay is still gated during the initial spawn invocation");
        }) == Completion::Committed && s.world.spawnForwarded() &&
              q.childReturned(spawn->receipt, scope) == Queue::Complete::FinishedPrefix &&
              q.charged().frames == 3 && q.finish(root, scope),
              "both world publication and queue finish normally with one cumulative lease");
    }
    std::cout << "11 exact-world milestone and composition groups passed (pure C++; no BDS or sockets)\n";
}
