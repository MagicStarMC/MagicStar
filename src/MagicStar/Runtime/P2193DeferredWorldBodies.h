#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace magicstar::p2193_offline {

// One pure queue per stable ingress record. The native caller is responsible
// for proving these opaque identities and classifying the packet from its
// trusted outbound route. No peer, packet, runtime or socket object is held.
class DeferredWorldBodies {
    struct Issuer {};
public:
    struct Scope {
        std::uint64_t owner, world, ownerEpoch, generation, peerWitness;
        bool valid() const { return owner && world && ownerEpoch && generation && peerWitness; }
        friend bool operator==(const Scope&, const Scope&) = default;
    };
    class Parent {
        friend DeferredWorldBodies;
        std::shared_ptr<const Issuer> issuer_;
        std::uint64_t serial_;
        Parent(std::shared_ptr<const Issuer> issuer, std::uint64_t serial)
            : issuer_(std::move(issuer)), serial_(serial) {}
    };
    enum class Kind { ItemRegistry, Biomes, InitialSpawn, LevelChunk, SubChunk };
    struct Limits { std::size_t frames, bytes; };
    static constexpr Limits hardLimits{64, 1024 * 1024};
    enum class Insert { Accepted, WrongScope, WrongPhase, Ineligible, Limit };
    enum class Complete { StaleReceipt, FinishedPrefix, Retired };
    struct Counters { std::size_t frames, bytes; };
    class Receipt {
        friend DeferredWorldBodies;
        Parent parent_;
        std::uint64_t ordinal_;
        Receipt(Parent parent, std::uint64_t ordinal)
            : parent_(std::move(parent)), ordinal_(ordinal) {}
    };
    struct Owned {
        Kind kind;
        // Detached contents, bounded by the originating lease until retire.
        std::string body;
        Receipt receipt;
    };

    explicit DeferredWorldBodies(Scope record, Limits limits = hardLimits)
        : record_(record), limits_{limits.frames < hardLimits.frames ? limits.frames : hardLimits.frames,
                                  limits.bytes < hardLimits.bytes ? limits.bytes : hardLimits.bytes} {}
    DeferredWorldBodies(const DeferredWorldBodies&) = delete;
    DeferredWorldBodies& operator=(const DeferredWorldBodies&) = delete;
    DeferredWorldBodies(DeferredWorldBodies&&) = delete;
    DeferredWorldBodies& operator=(DeferredWorldBodies&&) = delete;

    [[nodiscard]] std::optional<Parent> reserve(std::uint64_t serial, Scope live) {
        if (phase_ != Phase::Idle || poisoned_ || !record_.valid() || live != record_ ||
            serial <= lastReservedSerial_) return {};
        lastReservedSerial_ = serial;
        phase_ = Phase::Reserved;
        return Parent{issuer_, serial};
    }

    [[nodiscard]] bool markParentInvoked(Parent parent, Scope live) {
        if (!matches(parent, live) || phase_ != Phase::Reserved) return false;
        phase_ = Phase::ParentInvoked;
        return true;
    }

    // Only called by an explicit selected synchronous callback on the native
    // stack for this parent or its exact in-flight child. The caller mints the
    // equivalent current witness from BDS+ledger; never from an address alone.
    [[nodiscard]] Insert defer(Parent parent, Scope live, Kind kind, std::string_view serializedWorldBody) {
        if (!matches(parent, live)) return Insert::WrongScope;
        if (phase_ != Phase::ParentInvoked &&
            (phase_ != Phase::Draining || !inFlight_ || !inFlight_->invoked)) return Insert::WrongPhase;
        if (!eligible(kind)) return Insert::Ineligible;
        if (charged_.frames >= limits_.frames || serializedWorldBody.size() > limits_.bytes - charged_.bytes)
            return Insert::Limit;
        // Bound before allocating; never move in someone else's potentially
        // overallocated string or store a borrowed view.
        queue_.push_back(Frame{kind, std::string(serializedWorldBody)});
        ++charged_.frames;
        charged_.bytes += serializedWorldBody.size();
        return Insert::Accepted;
    }

    // Caller may invoke only after a normal *actual* native parent return
    // and successful publication through the separate world barrier.
    [[nodiscard]] bool parentCommittedAfterReturn(Parent parent, Scope live) {
        if (!matches(parent, live) || phase_ != Phase::ParentInvoked) return false;
        phase_ = Phase::Draining;
        return true;
    }

    [[nodiscard]] std::optional<Owned> take(Parent parent, Scope live) {
        if (!matches(parent, live) || phase_ != Phase::Draining || inFlight_ || queue_.empty()) return {};
        const Receipt receipt{parent, ++lastChildOrdinal_};
        auto frame = std::move(queue_.front());
        queue_.pop_front();
        inFlight_ = Flight{receipt, false};
        // Taking a frame (or later returning normally) does NOT free budget.
        // A reentrant native callback may enqueue again during each child.
        return Owned{frame.kind, std::move(frame.body), receipt};
    }

    [[nodiscard]] bool markChildInvoked(const Receipt& receipt, Scope live) {
        if (!matchChild(receipt) || live != record_ || inFlight_->invoked) return false;
        inFlight_->invoked = true;
        return true;
    }

    [[nodiscard]] Complete childReturned(const Receipt& receipt, Scope live) {
        if (!matchChild(receipt) || !inFlight_->invoked) return Complete::StaleReceipt;
        if (live != record_) {
            poisoned_ = true;
            reset();
            return Complete::Retired;
        }
        inFlight_.reset();
        return Complete::FinishedPrefix;
    }

    [[nodiscard]] bool abandonPossibleChild(const Receipt& receipt) {
        if (!matchChild(receipt) || !inFlight_->invoked) return false;
        poisoned_ = true;
        reset();
        return true;
    }

    // Old exact owner/ticket cleanup, including pre-call veto, parent throw,
    // owner swap or timeout. Never sends, publishes or disconnects.
    [[nodiscard]] bool retire(Parent parent) {
        if (!owns(parent)) return false;
        if (phase_ != Phase::Reserved) poisoned_ = true;
        reset();
        return true;
    }

    [[nodiscard]] bool finish(Parent parent, Scope live) {
        if (!matches(parent, live) || phase_ != Phase::Draining || inFlight_ || !queue_.empty()) return false;
        reset();
        return true;
    }

    [[nodiscard]] Counters charged() const { return charged_; }

private:
    enum class Phase { Idle, Reserved, ParentInvoked, Draining };
    struct Frame { Kind kind; std::string body; };
    struct Flight { Receipt receipt; bool invoked; };
    static bool eligible(Kind kind) {
        switch (kind) {
        case Kind::ItemRegistry: case Kind::Biomes: case Kind::InitialSpawn:
        case Kind::LevelChunk: case Kind::SubChunk: return true;
        }
        return false;
    }
    bool owns(const Parent& parent) const {
        return phase_ != Phase::Idle && parent.issuer_ == issuer_ && parent.serial_ == lastReservedSerial_;
    }
    bool matches(const Parent& parent, Scope live) const { return owns(parent) && live == record_; }
    bool matchChild(const Receipt& receipt) const {
        return phase_ == Phase::Draining && inFlight_ && owns(receipt.parent_) &&
               inFlight_->receipt.ordinal_ == receipt.ordinal_;
    }
    void reset() {
        queue_.clear();
        inFlight_.reset();
        lastChildOrdinal_ = 0;
        charged_ = {};
        phase_ = Phase::Idle;
    }

    const Scope record_;
    const Limits limits_;
    // Both parent tickets and child receipts can outlive a rebuilt queue.
    const std::shared_ptr<const Issuer> issuer_ = std::make_shared<const Issuer>();
    Phase phase_ = Phase::Idle;
    bool poisoned_ = false;
    std::uint64_t lastReservedSerial_ = 0;
    std::uint64_t lastChildOrdinal_ = 0;
    Counters charged_{};
    std::optional<Flight> inFlight_;
    std::deque<Frame> queue_;
};

} // namespace magicstar::p2193_offline
