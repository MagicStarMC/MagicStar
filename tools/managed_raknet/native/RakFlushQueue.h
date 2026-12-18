#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <utility>

namespace magicstar::lab {

// One queue per leaf. Only the BDS event thread may invoke these callbacks.
class RakFlushQueue {
    struct Pending {
        int64_t ticket;
        std::function<void()> callback;
    };
    std::mutex mutex;
    int64_t submitted{};
    std::deque<Pending> pending;

public:
    bool submit(auto enqueue) {
        std::scoped_lock lock(mutex);
        auto ticket = enqueue();
        if (ticket <= submitted) return false;
        submitted = ticket;
        return true;
    }

    bool schedule(std::function<void()>&& callback) {
        if (!callback) return true;
        std::scoped_lock lock(mutex);
        if (pending.size() >= 256) return false;
        pending.push_back({submitted, std::move(callback)});
        return true;
    }

    // A callback may send, flush, or close synchronously. Revalidate before
    // each invocation and leave any reentrant flush for the next event tick.
    void pump(int64_t completed, auto stillCurrent) {
        size_t count;
        {
            std::scoped_lock lock(mutex);
            count = pending.size();
        }
        for (size_t i = 0; i < count; ++i) {
            std::function<void()> callback;
            {
                std::scoped_lock lock(mutex);
                if (pending.empty() || pending.front().ticket > completed) return;
                callback = std::move(pending.front().callback);
                pending.pop_front();
            }
            if (!stillCurrent()) return;
            callback();
        }
    }
};
}
