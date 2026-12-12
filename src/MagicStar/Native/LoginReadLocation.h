#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <system_error>
#include <utility>

namespace magicstar::native {

// This stores native source locations ONLY, never ErrorInfo context, server
// messages, parsed client data or anything derived from either signed member.
struct LoginReadLocation {
    std::uint64_t file = 0;
    unsigned line = 0;

    explicit operator bool() const noexcept { return file && line; }
};

struct LoginReadTrace {
    LoginReadLocation cause;
    LoginReadLocation caller;
};

// Both hooks are expected to run synchronously on the same network thread.
// Correlate a single result with its matching controller and error. If BDS
// changes that delivery or omits the locations, report no trace.
class LoginReadEvidence {
    using Clock = std::chrono::steady_clock;
    struct Sample {
        const void* controller;
        std::error_code code;
        Clock::time_point at;
        LoginReadTrace trace;
    };
    std::optional<Sample> pending_;

public:
    void clear() noexcept { pending_.reset(); }

    void remember(const void* controller, std::error_code code, Clock::time_point at,
                  LoginReadTrace trace) noexcept {
        clear();
        if (controller && trace.cause) pending_.emplace(Sample{controller, code, at, trace});
    }

    [[nodiscard]] LoginReadTrace take(const void* controller, std::error_code code,
                                      Clock::time_point at) noexcept {
        auto sample = std::exchange(pending_, std::nullopt);
        if (!sample || !controller || sample->controller != controller || sample->code != code ||
            at < sample->at || at - sample->at > std::chrono::milliseconds(100)) return {};
        return sample->trace;
    }
};

} // namespace magicstar::native
