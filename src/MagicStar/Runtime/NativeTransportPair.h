#pragma once

// Offline consumer contract sketch, not an LL/BDS adapter. No network APIs.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace magicstar::native_transport_pair {

struct Scope {
    std::uint64_t owner, epoch, world;
    constexpr bool valid() const noexcept { return owner && epoch && world; }
    friend bool operator==(Scope const&, Scope const&) = default;
};

enum class Lane { RakNet, NetherNet };
constexpr std::array lanes{Lane::RakNet, Lane::NetherNet};
constexpr std::size_t index(Lane lane) noexcept {
    return lane == Lane::RakNet ? 0 : 1;
}
enum class Provider { EngineNative, Other };
enum class Authentication { OriginalNative, Other };
enum class Rights { OwnNewListener, ObserveExistingListener };
enum class NativePhase { Unknown, Preparing, Active, Quiesced, Drained, Detached, Aborted };

struct Capability {
    Scope scope;
    Lane lane;
    Provider provider;
    Authentication auth;
};

class NativeOwner;

class PairTicket {
    friend class NativeOwner;
    Scope scope_;
    std::uint64_t token_;
    PairTicket(Scope scope, std::uint64_t token) noexcept : scope_(scope), token_(token) {}
public:
    Scope scope() const noexcept { return scope_; }
    bool valid() const noexcept { return scope_.valid() && token_ != 0; }
    friend bool operator==(PairTicket const&, PairTicket const&) = default;
};

class TransportLease {
    friend class NativeOwner;
    PairTicket pair_;
    Capability capability_;
    Rights rights_;
    std::uint64_t generation_;
    TransportLease(PairTicket pair, Capability capability, Rights rights, std::uint64_t generation) noexcept
        : pair_(pair), capability_(capability), rights_(rights), generation_(generation) {}
public:
    Lane lane() const noexcept { return capability_.lane; }
    Rights rights() const noexcept { return rights_; }
    bool belongsTo(PairTicket const& pair, Lane expected) const noexcept {
        return pair_ == pair && capability_.scope == pair.scope() && lane() == expected &&
               capability_.provider == Provider::EngineNative &&
               capability_.auth == Authentication::OriginalNative && generation_ != 0 &&
               (rights_ == Rights::OwnNewListener || rights_ == Rights::ObserveExistingListener);
    }
    bool sameRegistration(TransportLease const& other) const noexcept {
        return pair_ == other.pair_ && capability_.scope == other.capability_.scope &&
               lane() == other.lane() && rights_ == other.rights_ && generation_ == other.generation_;
    }
};

enum class EventPhase { NativeTransportAccepted, NativeApplicationAuthenticated };
class NativeEvent {
    friend class NativeOwner;
    TransportLease lease_;
    EventPhase phase_;
    std::uint64_t connectionEpoch_;
    NativeEvent(TransportLease const& lease, EventPhase phase, std::uint64_t connectionEpoch) noexcept
        : lease_(lease), phase_(phase), connectionEpoch_(connectionEpoch) {}
public:
    TransportLease const& lease() const noexcept { return lease_; }
    EventPhase phase() const noexcept { return phase_; }
    std::uint64_t connectionEpoch() const noexcept { return connectionEpoch_; }
};

// To implement upstream, not by inspecting or replacing private BDS fields.
// All operations run on the same owner scheduler. Tickets are owner-issued,
// never reused within a scope. phase() queries the exact ticket across scope
// changes (or returns Unknown), not the active registration with the same
// numeric token. Every mutator independently verifies the current scope.
// A false commit leaves both preparations unpublished. Observing an existing
// listener never acquires the underlying listener's lifecycle privileges.
class NativeOwner {
public:
    virtual ~NativeOwner() = default;
    virtual Scope scope() const noexcept = 0;
    virtual std::optional<Capability> capability(Scope, Lane) const noexcept = 0;
    virtual std::optional<PairTicket> begin(Scope) noexcept = 0;
    virtual std::optional<TransportLease> prepare(PairTicket const&, Lane) noexcept = 0;
    virtual bool commit(PairTicket const&, std::array<TransportLease, 2> const&) noexcept = 0;
    virtual bool abort(PairTicket const&) noexcept = 0;
    // Scope and phase are side-effect-free owner-scheduler snapshots.
    virtual NativePhase phase(PairTicket const&) const noexcept = 0;
    // Authoritative at return, even if checking reentered native lifecycle:
    // validate the exact live registration, connection epoch and auth phase.
    virtual bool eventIsCurrent(NativeEvent const&) const noexcept = 0;
    virtual bool stopAccepting(PairTicket const&) noexcept = 0;
    virtual bool drain(PairTicket const&) noexcept = 0;
    virtual bool detach(PairTicket const&) noexcept = 0;

protected:
    static PairTicket issuePair(Scope scope, std::uint64_t token) noexcept { return {scope, token}; }
    static TransportLease issueLease(PairTicket pair, Capability capability, Rights rights,
                                     std::uint64_t generation) noexcept {
        return {pair, capability, rights, generation};
    }
    static NativeEvent observe(TransportLease const& lease, EventPhase phase,
                               std::uint64_t connectionEpoch) noexcept {
        return {lease, phase, connectionEpoch};
    }
};

enum class Start { Ready, Unavailable, ScopeMismatch, Busy, PrepareFailed, CommitFailed, CleanupPending };
enum class Stop { AlreadyStopped, Stopped, CleanupPending };
enum class EventDisposition { Ignore, TransportObserved, ApplicationAuthenticated };

class Coordinator {
    enum class State { Idle, Preparing, Live, Closing, Aborting };
    struct Operation {
        bool& active;
        explicit Operation(bool& value) noexcept : active(value) { active = true; }
        ~Operation() { active = false; }
        Operation(Operation const&) = delete;
        Operation& operator=(Operation const&) = delete;
    };

public:
    // The adapter and its scheduling context outlive this consumer. Null is
    // the production fallback until a supported upstream adapter exists.
    // Finish stop() explicitly before destroying either the consumer or its
    // scheduler/adapter. The destructor does not start asynchronous cleanup.
    explicit Coordinator(NativeOwner* owner = nullptr) noexcept : owner_(owner) {}
    Coordinator(Coordinator const&) = delete;
    Coordinator& operator=(Coordinator const&) = delete;

    [[nodiscard]] Start start(Scope expected) noexcept {
        if (inOperation_ || state_ != State::Idle) return Start::Busy;
        if (!owner_) return Start::Unavailable;
        const Operation operation(inOperation_);
        if (!expected.valid() || owner_->scope() != expected) return Start::ScopeMismatch;

        for (auto lane : lanes) {
            const auto c = owner_->capability(expected, lane);
            if (!c) return Start::Unavailable;
            if (c->scope != expected || c->lane != lane) return Start::ScopeMismatch;
            if (c->provider != Provider::EngineNative || c->auth != Authentication::OriginalNative)
                return Start::Unavailable;
        }

        if (owner_->scope() != expected) return Start::ScopeMismatch;
        ticket_ = owner_->begin(expected);
        if (!ticket_) return Start::PrepareFailed;
        if (!ticket_->valid() || ticket_->scope() != expected) {
            // Do not call even abort on a misissued, untrusted scope/nonce.
            ticket_.reset();
            return Start::ScopeMismatch;
        }
        state_ = State::Preparing;
        for (auto lane : lanes) {
            if (!sameScope()) return failPrepared(Start::ScopeMismatch);
            auto lease = owner_->prepare(*ticket_, lane);
            if (!lease) return failPrepared(Start::PrepareFailed);
            if (!lease->belongsTo(*ticket_, lane)) return failPrepared(Start::ScopeMismatch);
            leases_[index(lane)] = *lease;
        }
        if (!sameScope()) return failPrepared(Start::ScopeMismatch);

        // A single upstream commit is an actual requirement; two start calls
        // or a plugin-side rollback after publication are not equivalent.
        if (!owner_->commit(*ticket_, {*leases_[0], *leases_[1]}))
            return failPrepared(Start::CommitFailed);
        const auto committed = owner_->phase(*ticket_);
        if (!sameScope() || committed != NativePhase::Active) {
            // The old exact ticket may have committed just before a scope
            // change. It must not publish Ready in the replacement scope.
            state_ = State::Closing;
            if (retired(committed)) { clear(); return Start::ScopeMismatch; }
            return Start::CleanupPending;
        }
        state_ = State::Live;
        return Start::Ready;
    }

    [[nodiscard]] EventDisposition accept(NativeEvent const& event) noexcept {
        if (inOperation_ || state_ != State::Live) return EventDisposition::Ignore;
        const Operation operation(inOperation_);
        if (!sameScope()) return EventDisposition::Ignore;
        const auto lane = event.lease().lane();
        if (lane != Lane::RakNet && lane != Lane::NetherNet) return EventDisposition::Ignore;
        auto const& expected = leases_[index(lane)];
        if (!expected || !event.lease().belongsTo(*ticket_, lane) ||
            !expected->sameRegistration(event.lease()) || event.connectionEpoch() == 0 ||
            !owner_->eventIsCurrent(event) || owner_->phase(*ticket_) != NativePhase::Active ||
            !sameScope()) return EventDisposition::Ignore;
        switch (event.phase()) {
        case EventPhase::NativeTransportAccepted: return EventDisposition::TransportObserved;
        case EventPhase::NativeApplicationAuthenticated: return EventDisposition::ApplicationAuthenticated;
        }
        return EventDisposition::Ignore;
    }

    // Idempotent, retryable owner-scheduler step. For a borrowed listener,
    // stop/drain/detach withdraw only this registration, not the listener.
    [[nodiscard]] Stop stop() noexcept {
        if (inOperation_) return Stop::CleanupPending;
        if (state_ == State::Idle) return Stop::AlreadyStopped;
        const Operation operation(inOperation_);
        if (state_ == State::Aborting)
            return abortPrepared() ? Stop::Stopped : Stop::CleanupPending;

        // Local callback consumption stops before invoking upstream.
        state_ = State::Closing;
        auto phase = owner_->phase(*ticket_);
        if (phase == NativePhase::Active) {
            if (!sameScope() || !owner_->stopAccepting(*ticket_)) return Stop::CleanupPending;
            phase = owner_->phase(*ticket_);
            if (phase != NativePhase::Quiesced) return Stop::CleanupPending;
        }
        if (phase == NativePhase::Quiesced) {
            if (!sameScope() || !owner_->drain(*ticket_)) return Stop::CleanupPending;
            phase = owner_->phase(*ticket_);
            if (phase != NativePhase::Drained) return Stop::CleanupPending;
        }
        if (phase == NativePhase::Drained) {
            if (!sameScope() || !owner_->detach(*ticket_)) return Stop::CleanupPending;
            phase = owner_->phase(*ticket_);
        }
        if (!retired(phase)) return Stop::CleanupPending;
        clear();
        return Stop::Stopped;
    }

private:
    Start failPrepared(Start problem) noexcept {
        // Do not individually release an invalidly returned lease. Scoped
        // abort asks the upstream owner to release only its own preparations
        // under the exact verified ticket, including any borrowed observation.
        state_ = State::Aborting;
        return abortPrepared() ? problem : Start::CleanupPending;
    }
    bool sameScope() const noexcept { return owner_->scope() == ticket_->scope(); }
    static bool retired(NativePhase phase) noexcept {
        return phase == NativePhase::Aborted || phase == NativePhase::Detached;
    }
    bool abortPrepared() noexcept {
        const auto phase = owner_->phase(*ticket_);
        if (!retired(phase) &&
            (!sameScope() || phase != NativePhase::Preparing || !owner_->abort(*ticket_) ||
             !retired(owner_->phase(*ticket_)))) return false;
        clear();
        return true;
    }
    void clear() noexcept {
        leases_ = {};
        ticket_.reset();
        state_ = State::Idle;
    }

    NativeOwner* owner_;
    State state_ = State::Idle;
    // The adapter uses one owner scheduler, but may synchronously feed back
    // into the consumer. Guard every entry, including calls made before begin
    // returns a ticket and those made by native event validation.
    bool inOperation_ = false;
    std::optional<PairTicket> ticket_;
    std::array<std::optional<TransportLease>, 2> leases_{};
};

} // namespace magicstar::native_transport_pair
