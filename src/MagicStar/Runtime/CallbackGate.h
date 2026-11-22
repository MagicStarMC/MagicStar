#pragma once

#include <cstddef>
#include <mutex>
#include <utility>

namespace magicstar {

// Each registration owns its gate. EventBus snapshots can still hold the old
// listener after removal, so a closed gate stays closed across re-enable.
class CallbackGate {
public:
    class Lease {
    public:
        Lease(Lease const&) = delete;
        Lease& operator=(Lease const&) = delete;
        Lease(Lease&& other) noexcept : mGate(std::exchange(other.mGate, nullptr)) {}

        ~Lease() {
            if (mGate) {
                std::scoped_lock lock(mGate->mMutex);
                --mGate->mEntered;
            }
        }

        explicit operator bool() const noexcept { return mGate != nullptr; }

    private:
        friend class CallbackGate;
        explicit Lease(CallbackGate* gate) : mGate(gate) {}

        CallbackGate* mGate;
    };

    [[nodiscard]] Lease tryEnter() {
        std::scoped_lock lock(mMutex);
        if (mClosed) return Lease(nullptr);
        ++mEntered;
        return Lease(this);
    }

    void close() {
        std::scoped_lock lock(mMutex);
        mClosed = true;
    }

    // A callback may re-enter disable or need the thread that is disabling
    // the mod. A busy gate makes disable retryable without waiting on either.
    [[nodiscard]] bool tryCloseWhenIdle() {
        std::scoped_lock lock(mMutex);
        if (mEntered != 0) return false;
        mClosed = true;
        return true;
    }

private:
    std::mutex mMutex;
    std::size_t mEntered = 0;
    bool mClosed = false;
};

} // namespace magicstar
