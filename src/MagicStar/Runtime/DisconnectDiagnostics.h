#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <utility>

namespace magicstar {

// Both the level tick listener and native connection callbacks hold mIngressMutex.
// A tick interval can include scheduling delays. It is not a network latency measurement.
class DisconnectDiagnostics {
public:
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    static constexpr auto GapThreshold = std::chrono::milliseconds{250};
    static constexpr auto Window = std::chrono::seconds{10};

    struct Sample {
        std::uint64_t sequence;
        int protocol;
        std::int64_t durationMs;
        std::int64_t tickAgeMs;
        std::int64_t recentTickGapMs;
    };

    // Rate-limit only the standalone warning. Every close sees the latest gap.
    [[nodiscard]] std::optional<std::int64_t> tick(Time now) noexcept {
        const auto previous = std::exchange(mLastTick, now);
        if (!previous || now - *previous < GapThreshold) return {};
        mGapEnd = now;
        mGapMs = millis(now - *previous);
        if (mLastWarning && now - *mLastWarning < Window) return {};
        mLastWarning = now;
        return mGapMs;
    }

    [[nodiscard]] std::optional<Sample> close(auto& record, Time now) const noexcept {
        // Native teardown can re-enter before the retained generation is erased.
        const auto start = std::exchange(record.boundAt, std::nullopt);
        if (!start) return {};
        const bool recent = mGapEnd && *mGapEnd >= *start && now - *mGapEnd < Window;
        return Sample{record.sequence, record.protocol, millis(now - *start),
                      mLastTick ? millis(now - *mLastTick) : -1, recent ? mGapMs : 0};
    }

private:
    static std::int64_t millis(Clock::duration duration) noexcept {
        return std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();
    }

    std::optional<Time> mLastTick;
    std::optional<Time> mGapEnd;
    std::optional<Time> mLastWarning;
    std::int64_t mGapMs{};
};

} // namespace magicstar
