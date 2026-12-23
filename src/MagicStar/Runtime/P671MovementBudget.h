#pragma once

#include <chrono>
#include <optional>

namespace magicstar {

// Per retained session and monotonic wall clock, not a client-selected tick.
// Vanilla sends one input each 20 Hz tick; allow normal batching on top of that.
class P671MovementBudget {
public:
    [[nodiscard]] bool take(std::chrono::steady_clock::time_point now) {
        constexpr auto interval = std::chrono::milliseconds(25);
        constexpr auto burst = 12;
        const auto earliest = now - (burst - 1) * interval;
        if (!mNext || *mNext < earliest) mNext = earliest;
        if (*mNext > now) return false;
        *mNext += interval;
        return true;
    }

private:
    std::optional<std::chrono::steady_clock::time_point> mNext;
};

} // namespace magicstar
