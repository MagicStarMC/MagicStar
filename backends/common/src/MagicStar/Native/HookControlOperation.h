#pragma once

#include <atomic>

namespace magicstar::native {

class HookControlOperation {
public:
    explicit HookControlOperation(std::atomic_flag& busy) noexcept
        : mBusy(busy.test_and_set(std::memory_order_acquire) ? nullptr : &busy) {}

    HookControlOperation(HookControlOperation const&) = delete;
    HookControlOperation& operator=(HookControlOperation const&) = delete;

    ~HookControlOperation() {
        if (mBusy) mBusy->clear(std::memory_order_release);
    }

    explicit operator bool() const noexcept { return mBusy != nullptr; }

private:
    std::atomic_flag* mBusy;
};

} // namespace magicstar::native
