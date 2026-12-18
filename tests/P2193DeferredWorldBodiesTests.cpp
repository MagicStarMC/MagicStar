#include "MagicStar/Runtime/P2193DeferredWorldBodies.h"
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <type_traits>

using FIFO = magicstar::p2193_offline::DeferredWorldBodies;
using Kind = FIFO::Kind;
using Insert = FIFO::Insert;
using Complete = FIFO::Complete;
constexpr FIFO::Scope scope{10, 11, 12, 13, 14};
static_assert(!std::is_constructible_v<FIFO::Parent, FIFO::Scope, std::uint64_t>);
static_assert(!std::is_copy_constructible_v<FIFO> && !std::is_move_constructible_v<FIFO>);
static_assert(!std::is_copy_assignable_v<FIFO> && !std::is_move_assignable_v<FIFO>);

void check(bool valid, std::string_view failure) {
    if (!valid) { std::cerr << "FAIL " << failure << '\n'; std::exit(1); }
}
FIFO::Parent start(FIFO& q, std::uint64_t serial = 1, FIFO::Scope live = scope) {
    auto p = q.reserve(serial, live);
    check(p && q.markParentInvoked(*p, live), "reserve then mark ordered native invocation");
    return *p;
}

int main() {
    {
        FIFO q(scope);
        check(!q.reserve(0, scope), "zero serial cannot reserve");
        const auto parent = q.reserve(1, scope).value();
        check(q.defer(parent, scope, Kind::ItemRegistry, "A") == Insert::WrongPhase &&
              !q.parentCommittedAfterReturn(parent, scope) && !q.take(parent, scope),
              "reserved but not actually invoked: no callback queue, commit or delivery");
        check(q.markParentInvoked(parent, scope) && !q.markParentInvoked(parent, scope), "one parent invocation");
        std::string transient("A\0B", 3);
        check(q.defer(parent, scope, Kind::ItemRegistry, transient) == Insert::Accepted, "owned first body");
        transient.assign("replace borrowed source");
        check(q.defer(parent, scope, Kind::Biomes, "next") == Insert::Accepted &&
              !q.take(parent, scope) && !q.finish(parent, scope), "capture cannot publish or pop");
        check(q.parentCommittedAfterReturn(parent, scope) && !q.parentCommittedAfterReturn(parent, scope),
              "one normal exact committed parent return opens drain");
        auto a = q.take(parent, scope);
        check(a && a->kind == Kind::ItemRegistry && a->body == std::string("A\0B", 3) && !q.take(parent, scope),
              "copy owns exact bytes; one detached child at a time");
        check(q.childReturned(a->receipt, scope) == Complete::StaleReceipt &&
              q.defer(parent, scope, Kind::SubChunk, "outside native") == Insert::WrongPhase,
              "detaching is not invoking; cannot forge callbacks or return");
        check(q.markChildInvoked(a->receipt, scope) &&
              q.childReturned(a->receipt, scope) == Complete::FinishedPrefix, "native prefix completes");
        auto b = q.take(parent, scope);
        check(b && b->kind == Kind::Biomes && b->body == "next" &&
              !q.markChildInvoked(a->receipt, scope) && q.markChildInvoked(b->receipt, scope) &&
              q.childReturned(b->receipt, scope) == Complete::FinishedPrefix,
              "exact FIFO, stale prior receipt cannot affect the next child");
        check(q.finish(parent, scope) && q.charged().frames == 0 && !q.reserve(1, scope),
              "finish exact ticket, deny replayed parent serial");
    }
    {
        FIFO q(scope, {3, 10});
        const auto parent = start(q);
        check(q.defer(parent, scope, Kind::ItemRegistry, "AAAA") == Insert::Accepted &&
              q.defer(parent, scope, Kind::Biomes, "BB") == Insert::Accepted &&
              q.parentCommittedAfterReturn(parent, scope), "budget fixture");
        auto a = q.take(parent, scope);
        check(a && q.charged().frames == 2 && q.charged().bytes == 6 &&
              q.markChildInvoked(a->receipt, scope), "detached frame remains charged");
        check(q.defer(parent, scope, Kind::LevelChunk, "CCCCC") == Insert::Limit &&
              q.defer(parent, scope, Kind::InitialSpawn, "CCCC") == Insert::Accepted &&
              q.defer(parent, scope, Kind::SubChunk, "") == Insert::Limit,
              "reentry sees detached bytes and total frame count, not pending-only count");
        check(q.childReturned(a->receipt, scope) == Complete::FinishedPrefix && q.charged().frames == 3 &&
              q.charged().bytes == 10, "completed prefix remains charged for the entire lease");
        auto b = q.take(parent, scope);
        check(b && b->body == "BB" && q.markChildInvoked(b->receipt, scope) &&
              q.defer(parent, scope, Kind::LevelChunk, "x") == Insert::Limit &&
              q.childReturned(b->receipt, scope) == Complete::FinishedPrefix, "later reentry cannot recycle budget");
        auto c = q.take(parent, scope);
        check(c && c->body == "CCCC" && q.markChildInvoked(c->receipt, scope) &&
              q.childReturned(c->receipt, scope) == Complete::FinishedPrefix && q.finish(parent, scope),
              "reentrant items append at tail and drain FIFO");
    }
    {
        FIFO q(scope);
        const auto parent = start(q);
        const FIFO::Scope wrongScopes[] = {
            {99,11,12,13,14}, {10,99,12,13,14}, {10,11,99,13,14}, {10,11,12,99,14}, {10,11,12,13,99}
        };
        for (const auto other : wrongScopes) {
            FIFO foreign(other);
            check(!foreign.reserve(1, scope), "cannot reserve for a different live scope");
            const auto foreignParent = start(foreign, 1, other);
            check(q.defer(parent, other, Kind::Biomes, "x") == Insert::WrongScope &&
                  q.defer(foreignParent, scope, Kind::Biomes, "x") == Insert::WrongScope &&
                  !q.parentCommittedAfterReturn(parent, other) && !q.retire(foreignParent),
                  "owner, world, owner epoch, generation, and peer witness are independent");
        }
        check(!q.reserve(2, scope) &&
              q.defer(parent, scope, static_cast<Kind>(99), "opaque synthetic bytes") == Insert::Ineligible &&
              q.charged().frames == 0, "wrong parent and unclassified routes cannot consume capacity");
        check(q.defer(parent, scope, Kind::ItemRegistry, "kept") == Insert::Accepted &&
              q.parentCommittedAfterReturn(parent, scope) && q.take(parent, scope).has_value(), "exact queue unaffected");
    }
    {
        FIFO q(scope);
        const auto parent = q.reserve(1, scope).value();
        check(q.retire(parent) && !q.reserve(1, scope),
              "definitely uninvoked parent may cancel but old ticket cannot replay");
        const auto next = start(q, 2);
        check(q.defer(parent, scope, Kind::Biomes, "stale") == Insert::WrongScope && !q.retire(parent) &&
              q.defer(next, scope, Kind::Biomes, "will retire") == Insert::Accepted &&
              q.retire(next) && !q.take(next, scope) && !q.reserve(3, scope) &&
              q.charged().frames == 0, "throw or uncertain parent clears exact queue and bars old scope replay");
    }
    {
        FIFO q(scope);
        const auto parent = start(q);
        check(q.defer(parent, scope, Kind::ItemRegistry, "first") == Insert::Accepted &&
              q.defer(parent, scope, Kind::Biomes, "second") == Insert::Accepted &&
              q.parentCommittedAfterReturn(parent, scope), "prepared two children");
        auto a = q.take(parent, scope);
        check(a && q.markChildInvoked(a->receipt, scope) &&
              q.abandonPossibleChild(a->receipt) && !q.take(parent, scope) &&
              q.childReturned(a->receipt, scope) == Complete::StaleReceipt &&
              !q.reserve(2, scope) && q.charged().bytes == 0,
              "possibly thrown child consumes its prefix; never replay or send the tail");
    }
    {
        FIFO q(scope);
        const auto parent = start(q);
        check(q.defer(parent, scope, Kind::ItemRegistry, "old") == Insert::Accepted &&
              q.parentCommittedAfterReturn(parent, scope), "old scope drain ready");
        auto old = q.take(parent, scope);
        check(old && q.markChildInvoked(old->receipt, scope), "detach old prefix");
        const FIFO::Scope successor{10,11,12,30,40};
        FIFO fresh(successor);
        const auto newParent = start(fresh, 1, successor);
        check(fresh.defer(newParent, successor, Kind::Biomes, "new") == Insert::Accepted &&
              fresh.parentCommittedAfterReturn(newParent, successor), "successor may reuse numeric parent");
        auto next = fresh.take(newParent, successor);
        check(next && !fresh.markChildInvoked(old->receipt, successor) &&
              !fresh.abandonPossibleChild(old->receipt) && !fresh.retire(parent) &&
              q.childReturned(old->receipt, successor) == Complete::Retired &&
              !q.take(parent, scope) && fresh.markChildInvoked(next->receipt, successor) &&
              fresh.childReturned(next->receipt, successor) == Complete::FinishedPrefix &&
              fresh.finish(newParent, successor),
              "stale post-call retires only its exact old ticket, cannot mutate the successor");
    }
    {
        FIFO q(scope);
        const auto parent = start(q);
        check(q.defer(parent, scope, Kind::InitialSpawn, "a") == Insert::Accepted &&
              q.parentCommittedAfterReturn(parent, scope), "old exact child ready");
        auto child = q.take(parent, scope);
        check(child && q.markChildInvoked(child->receipt, scope) &&
              q.childReturned(child->receipt, scope) == Complete::FinishedPrefix && q.finish(parent, scope),
              "first parent completed");
        const auto later = start(q, 2);
        check(q.defer(later, scope, Kind::SubChunk, "b") == Insert::Accepted &&
              q.parentCommittedAfterReturn(later, scope), "later parent ready");
        auto newChild = q.take(later, scope);
        check(newChild && !q.markChildInvoked(child->receipt, scope) &&
              !q.abandonPossibleChild(child->receipt) && !q.retire(parent) &&
              q.markChildInvoked(newChild->receipt, scope) &&
              q.childReturned(newChild->receipt, scope) == Complete::FinishedPrefix && q.finish(later, scope),
              "same-generation old receipt and reused ordinal cannot touch later parent");
    }
    {
        FIFO q(scope, {2, 0});
        const auto parent = start(q);
        check(q.defer(parent, scope, Kind::ItemRegistry, "1") == Insert::Limit &&
              q.defer(parent, scope, Kind::Biomes, "") == Insert::Accepted &&
              q.defer(parent, scope, Kind::InitialSpawn, "") == Insert::Accepted &&
              q.defer(parent, scope, Kind::SubChunk, "") == Insert::Limit,
              "frame limit also bounds zero-byte inputs");
    }
    {
        FIFO first(scope), second(scope);
        const auto prepare = [](FIFO& q) {
            auto p = start(q);
            check(q.defer(p, scope, Kind::Biomes, "twin") == Insert::Accepted &&
                  q.parentCommittedAfterReturn(p, scope), "identical fixture scopes and serials");
            return p;
        };
        const auto left = prepare(first), right = prepare(second);
        check(!first.take(right, scope) && !second.retire(left), "foreign parent cannot drain or retire");
        auto a = first.take(left, scope), b = second.take(right, scope);
        check(a && b && !first.markChildInvoked(b->receipt, scope) &&
              !second.markChildInvoked(a->receipt, scope), "issuer must match for concurrent queues");
        check(first.markChildInvoked(a->receipt, scope) && second.markChildInvoked(b->receipt, scope) &&
              first.childReturned(b->receipt, scope) == Complete::StaleReceipt &&
              !second.abandonPossibleChild(a->receipt) &&
              first.childReturned(a->receipt, scope) == Complete::FinishedPrefix &&
              second.childReturned(b->receipt, scope) == Complete::FinishedPrefix &&
              !first.finish(right, scope) && first.finish(left, scope) && second.finish(right, scope),
              "same Scope/parent/ordinal cannot advance or abandon the other issuer");
    }
    {
        std::optional<FIFO> storage;
        auto& first = storage.emplace(scope);
        const void* originalAddress = static_cast<const void*>(std::addressof(first));
        const auto parent = start(first);
        check(first.defer(parent, scope, Kind::Biomes, "old") == Insert::Accepted &&
              first.parentCommittedAfterReturn(parent, scope), "old issuer prepared");
        auto old = first.take(parent, scope);
        check(old.has_value(), "retain original receipt after queue retirement");
        storage.reset();
        auto& rebuilt = storage.emplace(scope);
        check(originalAddress == static_cast<const void*>(std::addressof(rebuilt)),
              "fixture reconstructs the queue at the same address");
        const auto fresh = rebuilt.reserve(1, scope).value();
        check(!rebuilt.markParentInvoked(parent, scope) && !rebuilt.retire(parent) &&
              rebuilt.markParentInvoked(fresh, scope), "old parent cannot invoke or cancel rebuilt reservation");
        check(rebuilt.defer(parent, scope, Kind::Biomes, "stale") == Insert::WrongScope &&
              rebuilt.defer(fresh, scope, Kind::Biomes, "new") == Insert::Accepted &&
              !rebuilt.retire(parent) && !rebuilt.parentCommittedAfterReturn(parent, scope) &&
              rebuilt.parentCommittedAfterReturn(fresh, scope), "same address and same tuple now have a new issuer");
        auto next = rebuilt.take(fresh, scope);
        check(next && !rebuilt.markChildInvoked(old->receipt, scope) &&
              rebuilt.markChildInvoked(next->receipt, scope) &&
              rebuilt.childReturned(old->receipt, scope) == Complete::StaleReceipt &&
              !rebuilt.abandonPossibleChild(old->receipt) &&
              rebuilt.childReturned(next->receipt, scope) == Complete::FinishedPrefix &&
              rebuilt.finish(fresh, scope), "issuer lifetime is not the raw queue address");
    }
    std::cout << "10 owned-world FIFO groups passed (pure C++; no BDS or sockets)\n";
}
