#pragma once

#include <atomic>
#include <cassert>
#include <cstdint>
#include <utility>

namespace magicstar {

// Lifecycle code serializes preparation, activation and closing. A callback
// enters a single generation and holds no lifecycle lock while calling BDS.
class CallbackGate {
public:
    using Generation = std::uint32_t;

    class Lease {
    public:
        Lease(Lease const&) = delete;
        Lease& operator=(Lease const&) = delete;
        Lease(Lease&& other) noexcept : mGate(std::exchange(other.mGate, nullptr)) {}

        ~Lease() {
            if (mGate) mGate->mState.fetch_sub(1, std::memory_order_release);
        }

        explicit operator bool() const noexcept { return mGate != nullptr; }

    private:
        friend class CallbackGate;
        explicit Lease(CallbackGate* gate) : mGate(gate) {}

        CallbackGate* mGate;
    };

    [[nodiscard]] Generation prepare() noexcept {
        const auto idle = mState.load(std::memory_order_acquire);
        assert((idle & (kPhaseMask | kEntryCount)) == 0);
        const auto next = generationOf(idle) + Generation{1};
        mState.store(key(next) | kPrepared, std::memory_order_release);
        return next;
    }

    [[nodiscard]] bool activate(Generation generation) noexcept {
        auto prepared = key(generation) | kPrepared;
        return mState.compare_exchange_strong(
            prepared, key(generation) | kActive, std::memory_order_release, std::memory_order_relaxed);
    }

    [[nodiscard]] bool ownsRegistration(Generation generation) const noexcept {
        const auto current = mState.load(std::memory_order_acquire);
        return generationOf(current) == generation && (current & kPhaseMask) != 0;
    }

    [[nodiscard]] bool wasPrepared() const noexcept {
        return generationOf(mState.load(std::memory_order_acquire)) != 0;
    }

    [[nodiscard]] Lease tryEnter() noexcept {
        const auto current = mState.load(std::memory_order_acquire);
        return enter(current, generationOf(current));
    }

    [[nodiscard]] Lease tryEnter(Generation registration) noexcept {
        return enter(mState.load(std::memory_order_acquire), registration);
    }

    void close() noexcept {
        mState.fetch_and(~kPhaseMask, std::memory_order_acq_rel);
    }

    // Idle disable must never wait on a callback that can reenter BDS on
    // the disabling thread. A busy attempt leaves admission unchanged.
    [[nodiscard]] bool tryCloseWhenIdle() noexcept {
        auto current = mState.load(std::memory_order_acquire);
        while ((current & kEntryCount) == 0) {
            if (mState.compare_exchange_weak(
                    current, current & ~kPhaseMask, std::memory_order_acq_rel)) return true;
        }
        return false;
    }

private:
    static constexpr unsigned kGenerationShift = 32;
    static constexpr std::uint64_t kPrepared = std::uint64_t{1} << 30;
    static constexpr std::uint64_t kActive = std::uint64_t{1} << 31;
    static constexpr std::uint64_t kPhaseMask = kPrepared | kActive;
    static constexpr std::uint64_t kEntryCount = kPrepared - 1;

    static constexpr std::uint64_t key(Generation generation) noexcept {
        return std::uint64_t{generation} << kGenerationShift;
    }

    static constexpr Generation generationOf(std::uint64_t state) noexcept {
        return static_cast<Generation>(state >> kGenerationShift);
    }

    [[nodiscard]] Lease enter(std::uint64_t state, Generation generation) noexcept {
        while ((state & kActive) != 0 && generationOf(state) == generation &&
               (state & kEntryCount) != kEntryCount) {
            if (mState.compare_exchange_weak(state, state + 1, std::memory_order_acq_rel))
                return Lease(this);
        }
        return Lease(nullptr);
    }

    std::atomic_uint64_t mState{0};
};

} // namespace magicstar
