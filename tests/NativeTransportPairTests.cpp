#include "MagicStar/Runtime/NativeTransportPair.h"

#include <cstdlib>
#include <functional>
#include <iostream>
#include <string_view>
#include <vector>

using namespace magicstar::native_transport_pair;
namespace {

void require(bool ok, std::string_view failure) {
    if (!ok) {
        std::cerr << "FAIL: " << failure << '\n';
        std::exit(1);
    }
}

enum class Call { ProbeRak, ProbeNether, Begin, PrepareRak, PrepareNether, Commit, Abort, Stop, Drain, Detach };

struct MockNativeOwner final : NativeOwner {
    struct Record {
        PairTicket ticket;
        NativePhase stage;
        std::array<std::optional<TransportLease>, 2> registrations;
        std::array<bool, 2> published{};
        std::array<std::uint64_t, 2> currentPeer{1, 1};
        std::array<bool, 2> authenticated{true, true};
    };

    // Mock only: these are booleans, not real listening sockets or sessions.
    Scope liveScope{10, 20, 30};
    std::array<bool, 2> existing{};
    std::array<bool, 2> capabilityPresent{true, true};
    std::array<Provider, 2> provider{Provider::EngineNative, Provider::EngineNative};
    std::array<Authentication, 2> auth{Authentication::OriginalNative, Authentication::OriginalNative};
    std::optional<Lane> failPrepare;
    bool foreignCapability = false, foreignTicket = false, foreignLease = false, duplicateLane = false;
    bool bumpScopeAfterPrepare = false, rejectCommit = false, failAbort = false;
    bool invalidSecondRights = false;
    bool reuseNumericToken = false;
    bool failStop = false, failDrain = false, lieDetachOnce = false;
    unsigned abortedOwned = 0, abortedBorrowed = 0, detachedOwned = 0, detachedBorrowed = 0;
    unsigned commitCount = 0, beginCount = 0, abortCount = 0, forbidden = 0;
    mutable std::vector<Call> calls;
    std::function<void()> duringBegin, duringCommit, duringStop, duringPositiveEventValidation;
    std::vector<Record> records;

    Scope scope() const noexcept override { return liveScope; }

    Capability describe(Scope s, Lane lane) const noexcept {
        return {s, lane, provider[index(lane)], auth[index(lane)]};
    }

    std::optional<Capability> capability(Scope s, Lane lane) const noexcept override {
        calls.push_back(lane == Lane::RakNet ? Call::ProbeRak : Call::ProbeNether);
        if (!capabilityPresent[index(lane)] || s != liveScope) return {};
        auto c = describe(s, lane);
        if (foreignCapability && lane == Lane::NetherNet) ++c.scope.world;
        return c;
    }

    std::optional<PairTicket> begin(Scope s) noexcept override {
        calls.push_back(Call::Begin);
        ++beginCount;
        if (s != liveScope) return {};
        if (foreignTicket) {
            // Wrong-scope ticket cannot be treated as ours, even for abort.
            ++s.owner;
            return issuePair(s, beginCount);
        }
        auto t = issuePair(s, reuseNumericToken ? 1 : beginCount);
        records.push_back({t, NativePhase::Preparing, {}});
        if (duringBegin) duringBegin();
        return t;
    }

    Record* find(PairTicket const& pair) noexcept {
        for (auto& r : records) if (r.ticket == pair) return &r;
        return nullptr;
    }
    Record const* find(PairTicket const& pair) const noexcept {
        for (auto const& r : records) if (r.ticket == pair) return &r;
        return nullptr;
    }

    std::optional<TransportLease> prepare(PairTicket const& pair, Lane lane) noexcept override {
        calls.push_back(lane == Lane::RakNet ? Call::PrepareRak : Call::PrepareNether);
        auto* r = find(pair);
        if (!r || r->stage != NativePhase::Preparing || pair.scope() != liveScope ||
            r->registrations[index(lane)] || failPrepare == lane) return {};
        const auto rights = invalidSecondRights && lane == Lane::NetherNet ? static_cast<Rights>(91) :
                            (existing[index(lane)] ? Rights::ObserveExistingListener : Rights::OwnNewListener);
        auto native = issueLease(pair, describe(pair.scope(), lane), rights, index(lane) + 1);
        r->registrations[index(lane)] = native;
        if (lane == Lane::NetherNet) {
            if (bumpScopeAfterPrepare) ++liveScope.epoch;
            if (duplicateLane) return r->registrations[0];
            if (foreignLease) {
                auto capability = describe(pair.scope(), lane);
                ++capability.scope.owner;
                ++capability.scope.world;
                return issueLease(pair, capability, rights, 2);
            }
        }
        return native;
    }

    bool commit(PairTicket const& pair, std::array<TransportLease, 2> const& proposed) noexcept override {
        calls.push_back(Call::Commit);
        ++commitCount;
        auto* r = find(pair);
        if (!r || r->stage != NativePhase::Preparing || pair.scope() != liveScope || rejectCommit)
            return false;
        for (auto lane : lanes) {
            auto i = index(lane);
            if (!r->registrations[i] || !r->registrations[i]->sameRegistration(proposed[i]))
                return false;
        }
        require(!r->published[0] && !r->published[1], "prepare must not publish either registration");
        r->published = {true, true}; // indivisible contract in this single-scheduler model
        r->stage = NativePhase::Active;
        if (duringCommit) duringCommit();
        return true;
    }

    bool abort(PairTicket const& pair) noexcept override {
        calls.push_back(Call::Abort);
        ++abortCount;
        auto* r = find(pair);
        if (!r || r->stage != NativePhase::Preparing || pair.scope() != liveScope) {
            ++forbidden; return false;
        }
        if (failAbort) return false;
        for (auto& x : r->registrations) {
            if (x && x->rights() == Rights::OwnNewListener) ++abortedOwned;
            if (x && x->rights() == Rights::ObserveExistingListener) ++abortedBorrowed;
            x.reset();
        }
        r->stage = NativePhase::Aborted;
        return true;
    }

    NativePhase phase(PairTicket const& pair) const noexcept override {
        if (auto* r = find(pair)) return r->stage;
        return NativePhase::Unknown;
    }

    bool eventIsCurrent(NativeEvent const& event) const noexcept override {
        const auto i = index(event.lease().lane());
        for (auto const& r : records)
            if (r.stage == NativePhase::Active && r.ticket.scope() == liveScope && r.registrations[i] &&
                r.registrations[i]->sameRegistration(event.lease()) && r.currentPeer[i] == event.connectionEpoch()) {
                const bool valid = event.phase() == EventPhase::NativeTransportAccepted || r.authenticated[i];
                if (valid && duringPositiveEventValidation) duringPositiveEventValidation();
                return valid;
            }
        return false;
    }

    bool stopAccepting(PairTicket const& pair) noexcept override {
        calls.push_back(Call::Stop);
        auto* r = find(pair);
        if (!r || r->stage != NativePhase::Active || pair.scope() != liveScope) {
            ++forbidden; return false;
        }
        if (failStop) return false;
        if (duringStop) duringStop();
        r->stage = NativePhase::Quiesced;
        return true;
    }

    bool drain(PairTicket const& pair) noexcept override {
        calls.push_back(Call::Drain);
        auto* r = find(pair);
        if (!r || r->stage != NativePhase::Quiesced || pair.scope() != liveScope) {
            ++forbidden; return false;
        }
        if (failDrain) return false;
        r->stage = NativePhase::Drained;
        return true;
    }

    bool detach(PairTicket const& pair) noexcept override {
        calls.push_back(Call::Detach);
        auto* r = find(pair);
        if (!r || r->stage != NativePhase::Drained || pair.scope() != liveScope) {
            ++forbidden; return false;
        }
        if (lieDetachOnce) { lieDetachOnce = false; return true; }
        for (auto& x : r->registrations) {
            if (x && x->rights() == Rights::OwnNewListener) ++detachedOwned;
            if (x && x->rights() == Rights::ObserveExistingListener) ++detachedBorrowed;
            x.reset();
        }
        r->published = {};
        r->stage = NativePhase::Detached;
        return true;
    }

    NativeEvent event(Lane lane, EventPhase phase = EventPhase::NativeApplicationAuthenticated) const noexcept {
        auto const& r = records.back();
        return observe(r.registrations[index(lane)].value(), phase, r.currentPeer[index(lane)]);
    }

    void externallyRetire(std::size_t old, NativePhase retired) noexcept {
        auto& r = records[old];
        require(r.ticket.scope() != liveScope &&
                (retired == NativePhase::Aborted || retired == NativePhase::Detached), "fixture retirement scope");
        r.published = {};
        r.registrations = {};
        r.stage = retired;
    }

    bool startedBoth() const noexcept {
        return records.back().published == std::array{true, true};
    }
};

} // namespace

int main() {
    {
        Coordinator offline;
        require(offline.start({1, 2, 3}) == Start::Unavailable, "no adapter must not start");
        require(offline.stop() == Stop::AlreadyStopped, "unavailable stop is a no-op");
    }
    {
        MockNativeOwner owner;
        Coordinator c{&owner};
        require(c.start(owner.scope()) == Start::Ready, "setup for same-scope lifecycle reentry");
        auto event = owner.event(Lane::NetherNet);
        owner.duringPositiveEventValidation = [&] { owner.records.back().stage = NativePhase::Quiesced; };
        require(c.accept(event) == EventDisposition::Ignore,
                "never consume a previously valid event if the exact pair quiesced in the same scope");
        owner.calls.clear();
        require(c.stop() == Stop::Stopped && owner.calls == std::vector{Call::Drain, Call::Detach} &&
                !owner.forbidden, "only remaining lifecycle work after native quiesce");
    }
    {
        MockNativeOwner owner;
        Coordinator c{&owner};
        owner.existing[0] = true;
        owner.invalidSecondRights = true;
        require(c.start(owner.scope()) == Start::ScopeMismatch && owner.abortCount == 1 &&
                owner.commitCount == 0 && owner.existing[0] && !owner.forbidden,
                "unknown transport lease rights never publish or touch the borrowed listener");
    }
    {
        MockNativeOwner owner;
        Coordinator c{&owner};
        owner.capabilityPresent[1] = false;
        require(c.start(owner.scope()) == Start::Unavailable && owner.beginCount == 0,
                "both native capabilities checked before any reserve");
        owner.capabilityPresent[1] = true;
        owner.auth[1] = Authentication::Other;
        require(c.start(owner.scope()) == Start::Unavailable && owner.beginCount == 0,
                "no replacement authentication");
        owner.auth[1] = Authentication::OriginalNative;
        owner.provider[1] = Provider::Other;
        require(c.start(owner.scope()) == Start::Unavailable && owner.beginCount == 0,
                "no non-native alternate transport route");
    }
    {
        MockNativeOwner owner;
        Coordinator c{&owner};
        auto wrong = owner.scope(); ++wrong.world;
        require(c.start(wrong) == Start::ScopeMismatch && owner.calls.empty(), "foreign world denied");
        auto obsolete = owner.scope(); --obsolete.epoch;
        require(c.start(obsolete) == Start::ScopeMismatch && owner.calls.empty(), "foreign epoch denied");
        owner.foreignCapability = true;
        require(c.start(owner.scope()) == Start::ScopeMismatch && owner.beginCount == 0,
                "foreign capability denied");
        owner.foreignCapability = false;
        owner.foreignTicket = true;
        require(c.start(owner.scope()) == Start::ScopeMismatch && owner.abortCount == 0,
                "never roll back a misissued foreign ticket");
    }
    {
        MockNativeOwner owner;
        Coordinator c{&owner};
        owner.existing[1] = true;
        owner.failPrepare = Lane::NetherNet;
        require(c.start(owner.scope()) == Start::PrepareFailed && owner.abortedOwned == 1 &&
                owner.existing[1] && owner.commitCount == 0 && !owner.startedBoth() && !owner.forbidden,
                "second prepare failure only releases our new first lease");
    }
    {
        MockNativeOwner owner;
        Coordinator c{&owner};
        owner.existing[0] = true;
        owner.failPrepare = Lane::NetherNet;
        require(c.start(owner.scope()) == Start::PrepareFailed && owner.abortedBorrowed == 1 &&
                owner.abortedOwned == 0 && owner.existing[0] && !owner.detachedOwned && !owner.forbidden,
                "second prepare failure must preserve preexisting first listener");
    }
    for (auto duplicate : {false, true}) {
        MockNativeOwner owner;
        Coordinator c{&owner};
        owner.duplicateLane = duplicate;
        owner.foreignLease = !duplicate;
        require(c.start(owner.scope()) == Start::ScopeMismatch && owner.abortCount == 1 &&
                owner.abortedOwned == 2 && owner.commitCount == 0 && !owner.forbidden,
                "abort only the valid ticket when a lease is foreign or repeats the first lane");
    }
    {
        MockNativeOwner owner;
        Coordinator c{&owner};
        owner.reuseNumericToken = true;
        owner.bumpScopeAfterPrepare = true;
        require(c.start(owner.scope()) == Start::CleanupPending && owner.commitCount == 0 &&
                owner.abortCount == 0 && !owner.forbidden, "changed epoch must not abort through replacement owner scope");
        owner.bumpScopeAfterPrepare = false;
        Coordinator fresh{&owner};
        require(fresh.start(owner.scope()) == Start::Ready && owner.startedBoth() &&
                c.stop() == Stop::CleanupPending && !owner.abortCount && !owner.forbidden,
                "same numeric token in new scope cannot be selected by old abort");
        owner.externallyRetire(0, NativePhase::Aborted);
        require(c.stop() == Stop::Stopped && !owner.abortCount && owner.startedBoth(),
                "old preparation is reclaimed only after exact retirement proof");
        require(fresh.stop() == Stop::Stopped, "retire fresh fixture separately");
    }
    {
        MockNativeOwner owner;
        Coordinator c{&owner};
        owner.existing[1] = true;
        owner.rejectCommit = true;
        require(c.start(owner.scope()) == Start::CommitFailed && owner.abortCount == 1 &&
                owner.abortedBorrowed == 1 && owner.abortedOwned == 1 && owner.existing[1] &&
                !owner.startedBoth(), "failed atomic commit publishes neither and leaves existing alone");
    }
    {
        MockNativeOwner owner;
        Coordinator c{&owner};
        owner.failAbort = true;
        owner.failPrepare = Lane::NetherNet;
        require(c.start(owner.scope()) == Start::CleanupPending, "abort error reported");
        require(c.start(owner.scope()) == Start::Busy && owner.beginCount == 1, "do not lose an outstanding ticket");
        owner.failAbort = false;
        require(c.stop() == Stop::Stopped && c.stop() == Stop::AlreadyStopped &&
                owner.abortedOwned == 1 && !owner.detachedOwned, "retry only the old prepare abort");
    }
    {
        MockNativeOwner owner;
        Coordinator c{&owner};
        owner.existing[1] = true;
        owner.duringCommit = [&] {
            require(owner.startedBoth(), "only pair publication may become visible");
            require(c.accept(owner.event(Lane::RakNet)) == EventDisposition::Ignore,
                    "no dispatch until commit has returned");
        };
        require(c.start(owner.scope()) == Start::Ready && owner.startedBoth() &&
                owner.calls == std::vector{Call::ProbeRak, Call::ProbeNether, Call::Begin,
                                           Call::PrepareRak, Call::PrepareNether, Call::Commit},
                "validate both, prepare both, one commit");
        owner.records.back().authenticated[0] = false;
        require(c.accept(owner.event(Lane::RakNet)) == EventDisposition::Ignore &&
                c.accept(owner.event(Lane::RakNet, EventPhase::NativeTransportAccepted)) ==
                    EventDisposition::TransportObserved, "transport admission is not application authentication");
        owner.records.back().authenticated[0] = true;
        auto stalePeer = owner.event(Lane::RakNet);
        ++owner.records.back().currentPeer[0];
        require(c.accept(stalePeer) == EventDisposition::Ignore &&
                c.accept(owner.event(Lane::RakNet)) == EventDisposition::ApplicationAuthenticated,
                "ignore retired native connection generation even in same registered route");
        const auto previousBorrowed = owner.event(Lane::NetherNet);
        require(c.accept(previousBorrowed) == EventDisposition::ApplicationAuthenticated,
                "exact native authenticated event passes");
        owner.duringStop = [&] {
            require(c.accept(owner.event(Lane::RakNet)) == EventDisposition::Ignore,
                    "never dispatch a teardown callback");
        };
        owner.calls.clear();
        require(c.stop() == Stop::Stopped && owner.calls == std::vector{Call::Stop, Call::Drain, Call::Detach} &&
                owner.detachedOwned == 1 && owner.detachedBorrowed == 1 && owner.existing[1] &&
                !owner.forbidden, "quiesce then drain then verified detach; underlying borrowed listener preserved");
        require(c.start(owner.scope()) == Start::Ready && c.accept(previousBorrowed) == EventDisposition::Ignore &&
                c.accept(owner.event(Lane::NetherNet)) == EventDisposition::ApplicationAuthenticated,
                "stale registration event denied after restart with same native borrowed listener");
        MockNativeOwner foreign;
        ++foreign.liveScope.owner;
        Coordinator foreignConsumer{&foreign};
        require(foreignConsumer.start(foreign.scope()) == Start::Ready &&
                c.accept(foreign.event(Lane::NetherNet)) == EventDisposition::Ignore, "never trust foreign owner");
        auto fromPriorEpoch = owner.event(Lane::RakNet);
        ++owner.liveScope.epoch;
        owner.calls.clear();
        require(c.accept(fromPriorEpoch) == EventDisposition::Ignore &&
                c.stop() == Stop::CleanupPending && owner.calls.empty() && foreign.startedBoth() && owner.existing[1],
                "old scope stays read-only and stops consuming events");
        owner.externallyRetire(1, NativePhase::Detached);
        require(c.stop() == Stop::Stopped && owner.calls.empty() && foreign.startedBoth() && owner.existing[1],
                "old exact retirement clears local state, not the other owner");
        require(foreignConsumer.stop() == Stop::Stopped, "close foreign fixture separately");
    }
    {
        MockNativeOwner owner;
        Coordinator c{&owner};
        require(c.start(owner.scope()) == Start::Ready, "setup for partial shutdown");
        owner.calls.clear(); owner.failStop = true;
        require(c.stop() == Stop::CleanupPending && owner.calls == std::vector{Call::Stop},
                "a stop error cannot call drain/detach");
        owner.calls.clear(); owner.failStop = false; owner.failDrain = true;
        require(c.stop() == Stop::CleanupPending && owner.calls == std::vector{Call::Stop, Call::Drain},
                "a drain error cannot call detach");
        owner.calls.clear(); owner.failDrain = false; owner.lieDetachOnce = true;
        require(c.stop() == Stop::CleanupPending && owner.calls == std::vector{Call::Drain, Call::Detach} &&
                c.start(owner.scope()) == Start::Busy, "do not trust detach return without native phase proof");
        owner.calls.clear();
        require(c.stop() == Stop::Stopped && owner.calls == std::vector{Call::Detach} && !owner.forbidden,
                "retry only the failed detach of drained generation");
    }
    {
        MockNativeOwner owner;
        owner.reuseNumericToken = true;
        Coordinator old{&owner};
        owner.duringCommit = [&] { ++owner.liveScope.epoch; };
        require(old.start(owner.scope()) == Start::CleanupPending && owner.startedBoth(),
                "commit may have succeeded but must not publish Ready in a replacement epoch");
        owner.duringCommit = {};
        Coordinator fresh{&owner};
        require(fresh.start(owner.scope()) == Start::Ready && owner.startedBoth(), "same token in distinct epoch");
        owner.calls.clear();
        require(old.stop() == Stop::CleanupPending && owner.calls.empty() && owner.startedBoth() &&
                fresh.accept(owner.event(Lane::NetherNet)) == EventDisposition::ApplicationAuthenticated,
                "post-commit old ticket checks cannot stop the replacement epoch");
        owner.externallyRetire(0, NativePhase::Detached);
        require(old.stop() == Stop::Stopped && owner.calls.empty() && owner.startedBoth(),
                "explicit retirement proof for the old commit does not detach the new pair");
        require(fresh.stop() == Stop::Stopped && !owner.forbidden, "new pair retains its own shutdown path");
    }
    {
        MockNativeOwner owner;
        owner.reuseNumericToken = true;
        Coordinator old{&owner};
        require(old.start(owner.scope()) == Start::Ready, "setup for scope change in stop");
        owner.duringStop = [&] {
            ++owner.liveScope.owner;
            ++owner.liveScope.world;
            ++owner.liveScope.epoch;
        };
        owner.calls.clear();
        require(old.stop() == Stop::CleanupPending && owner.calls == std::vector{Call::Stop} && !owner.forbidden,
                "recheck scope between stopping and draining; never drain through a new owner");
        owner.duringStop = {};
        Coordinator fresh{&owner};
        require(fresh.start(owner.scope()) == Start::Ready, "new owner can reuse the numeric token");
        owner.calls.clear();
        require(old.stop() == Stop::CleanupPending && owner.calls.empty() && owner.startedBoth(),
                "old quiesced ticket cannot drain or detach the reused token");
        owner.externallyRetire(0, NativePhase::Detached);
        require(old.stop() == Stop::Stopped && owner.calls.empty() && owner.startedBoth(),
                "query original exact retired ticket only");
        require(fresh.stop() == Stop::Stopped && !owner.forbidden, "new owner shutdown is undisturbed");
    }
    {
        MockNativeOwner owner;
        Coordinator c{&owner};
        bool entered = false;
        owner.duringBegin = [&] {
            if (entered) return;
            entered = true;
            require(c.start(owner.scope()) == Start::Busy && c.stop() == Stop::CleanupPending,
                    "feedback before begin returns cannot replace or retire an unwitnessed ticket");
        };
        require(c.start(owner.scope()) == Start::Ready && owner.beginCount == 1 && owner.commitCount == 1,
                "one begin and one commit despite synchronous feedback");
        require(c.stop() == Stop::Stopped, "normal shutdown after start feedback");
    }
    {
        MockNativeOwner owner;
        Coordinator c{&owner};
        require(c.start(owner.scope()) == Start::Ready, "setup for synchronous stop feedback");
        bool entered = false;
        owner.duringStop = [&] {
            if (entered) return;
            entered = true;
            require(c.stop() == Stop::CleanupPending && c.start(owner.scope()) == Start::Busy,
                    "synchronous stop feedback cannot run a nested lifecycle operation");
        };
        owner.calls.clear();
        require(c.stop() == Stop::Stopped && c.stop() == Stop::AlreadyStopped &&
                owner.calls == std::vector{Call::Stop, Call::Drain, Call::Detach} && !owner.forbidden,
                "each native lifecycle step runs once despite feedback");
    }
    {
        MockNativeOwner owner;
        Coordinator c{&owner};
        require(c.start(owner.scope()) == Start::Ready, "setup for positive event with feedback");
        const auto event = owner.event(Lane::NetherNet);
        bool entered = false;
        owner.duringPositiveEventValidation = [&] {
            if (entered) return;
            entered = true;
            require(c.accept(event) == EventDisposition::Ignore && c.stop() == Stop::CleanupPending,
                    "a native witness cannot cause nested dispatch or reenter lifecycle");
        };
        require(c.accept(event) == EventDisposition::ApplicationAuthenticated && owner.startedBoth(),
                "stable exact event can publish once");
        owner.duringPositiveEventValidation = [&] { ++owner.liveScope.epoch; };
        require(c.accept(event) == EventDisposition::Ignore,
                "successful native validation is not current if the engine scope changed during it");
        owner.calls.clear();
        require(c.stop() == Stop::CleanupPending && owner.calls.empty(), "old scope transitions only by read-proof");
        owner.externallyRetire(0, NativePhase::Detached);
        require(c.stop() == Stop::Stopped && owner.calls.empty(), "old retired exact ticket cleared locally");
    }
    std::cout << "19 contract groups passed (pure mock, no sockets or BDS)\n";
}
