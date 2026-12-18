#pragma once
#include "MagicStar/Runtime/IngressConnections.h"
#include "MagicStar/Runtime/P2193WorldPublication.h"
#include <limits>

namespace magicstar::p2193_offline {

// Prototype for one retained receive record. Every call is made under the
// existing ledger lock; do not hold that lock during native send/conversion.
// The actual BDS lookup and retained-peer equality are the caller's duty.
// This class never calls a native writer, changes a packet, or disconnects.
template<typename Peer>
class WorldSendBarrier {
    struct Issuer {};
    using World = P2193WorldPublication;
    using Route = packet_adapters::P2193WorldRoute;
    using Payload = packet_adapters::P2193WorldPayload;
    using Projection = packet_adapters::P2193PreparedWorldPayload;
    using Disposition = packet_adapters::P2193WorldSendDisposition;
public:
    using Stamp = IngressSelection<Peer>;
    enum class Result { NotMilestone, Reject, Defer, Coalesced, Reserved };
    enum class Completion { NoMatch, Committed, Uncertain };
    class Ticket {
        friend WorldSendBarrier;
        std::shared_ptr<const Issuer> issuer;
        const World* world;
        std::uint64_t serial;
        Ticket(std::shared_ptr<const Issuer> owner, const World* target, std::uint64_t n)
            : issuer(std::move(owner)), world(target), serial(n) {}
    };
    struct Reservation { Result result; std::optional<Ticket> ticket{}; };
    struct PendingView { Payload payload; std::optional<std::uint64_t> runtimeId; };

    WorldSendBarrier() = default;
    WorldSendBarrier(const WorldSendBarrier&) = delete;
    WorldSendBarrier& operator=(const WorldSendBarrier&) = delete;
    WorldSendBarrier(WorldSendBarrier&&) = delete;
    WorldSendBarrier& operator=(WorldSendBarrier&&) = delete;

    [[nodiscard]] Reservation reserve(World& world, const Stamp& owner, Route route, bool pack,
                                     const World::Selection& selected, const Projection& projection) {
        if (!isMilestone(route.payload)) return {Result::NotMilestone};
        const auto pinned = packet_adapters::DescribeP2193WorldPacket(route.wireId);
        if (pinned.payload != route.payload || pinned.requirement != route.requirement ||
            !valid(owner) || uncertain_ || !pack) return {Result::Reject};
        if (pending_) {
            if (!same(owner, pending_->owner) || &world != pending_->world) return {Result::Reject};
            return {pending_->route.payload == route.payload ? Result::Coalesced : Result::Defer};
        }
        if (world.select(route, pack).disposition != Disposition::Forward ||
            selected.disposition != Disposition::Forward || projection.disposition != Disposition::Forward ||
            (route.payload == Payload::StartGame && (!projection.announcedRuntimeId || !*projection.announcedRuntimeId)) ||
            (route.payload == Payload::ItemRegistry && !projection.itemRegistry) ||
            serial_ == (std::numeric_limits<std::uint64_t>::max)()) return {Result::Reject};
        // Every fallible packet conversion and construction remains before markInvoked.
        // Keep only milestone metadata, never duplicate the converted packet body.
        const Ticket ticket(issuer_, &world, ++serial_);
        pending_.emplace(Pending{&world, owner, ticket, route, selected,
                                 {Disposition::Forward, {}, projection.announcedRuntimeId, projection.itemRegistry}});
        return {Result::Reserved, ticket};
    }

    // exactLive is captured again from the native table AND the current unique
    // ledger. After this succeeds, the caller must enter the original call
    // directly (no second fallible gate and no unchecked wrapper).
    [[nodiscard]] bool markInvoked(const World& world, const Stamp& owner, Ticket ticket, const Stamp& exactLive) {
        if (!matches(world, owner, ticket) || pending_->invoked || !same(owner, exactLive)) return false;
        pending_->invoked = true;
        return true;
    }

    // Only the chosen synchronous callback adapters may use this capability.
    // Generic gameplay authorization, getters and recipe/actor code cannot
    // see it. Callers must bound the token to the dynamic native-call scope
    // and independently supply an exact current witness.
    [[nodiscard]] std::optional<PendingView> pendingView(const World& world, const Stamp& owner, Ticket ticket,
                                                         const Stamp& exactLive) const {
        if (!matches(world, owner, ticket) || !pending_->invoked || !same(owner, exactLive)) return {};
        return PendingView{pending_->route.payload, pending_->projection.announcedRuntimeId};
    }

    [[nodiscard]] bool cancelBeforeOrigin(const World& world, const Stamp& owner, Ticket ticket) {
        if (!matches(world, owner, ticket) || pending_->invoked) return false;
        pending_.reset();
        return true;
    }

    [[nodiscard]] bool abandonPossibleOrigin(const World& world, const Stamp& owner, Ticket ticket) {
        if (!matches(world, owner, ticket) || !pending_->invoked) return false;
        // May have written a prefix; do not replay, promote, or disconnect here.
        uncertain_ = true;
        pending_.reset();
        return true;
    }

    [[nodiscard]] Completion completeAfterReturn(World& world, const Stamp& owner, Ticket ticket,
                                                  const Stamp& exactLive, bool pack) {
        if (!matches(world, owner, ticket) || !pending_->invoked) return Completion::NoMatch;
        if (!same(owner, exactLive) || !pack ||
            world.commit(pending_->route, pack, pending_->selection, pending_->projection) != Disposition::Forward) {
            (void)abandonPossibleOrigin(world, owner, ticket);
            return Completion::Uncertain;
        }
        pending_.reset();
        return Completion::Committed;
    }

private:
    struct Pending {
        const World* world;
        Stamp owner;
        Ticket ticket;
        Route route;
        World::Selection selection;
        Projection projection;
        bool invoked = false;
    };

    static bool isMilestone(Payload payload) {
        return payload == Payload::StartGame || payload == Payload::ItemRegistry ||
               payload == Payload::Biomes || payload == Payload::Spawn;
    }
    static bool valid(const Stamp& value) {
        return value.peer && value.sequence && value.protocol == 2193;
    }
    static bool same(const Stamp& first, const Stamp& second) {
        return valid(first) && valid(second) && first.sequence == second.sequence &&
               first.connection_identity == second.connection_identity && SameIngressPeer(first.peer, second.peer);
    }
    bool matches(const World& world, const Stamp& owner, Ticket ticket) const {
        return pending_ && ticket.issuer == issuer_ && ticket.world == &world &&
               pending_->world == &world && pending_->ticket.serial == ticket.serial &&
               same(owner, pending_->owner);
    }
    const std::shared_ptr<const Issuer> issuer_ = std::make_shared<const Issuer>();
    std::optional<Pending> pending_;
    std::uint64_t serial_ = 0;
    bool uncertain_ = false;
};

} // namespace magicstar::p2193_offline
