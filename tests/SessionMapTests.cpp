#include "MagicStar/ProtocolRegistry.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace magicstar::tests {

namespace {

void require(bool condition, char const* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

} // namespace

void runSessionMapTests() {
    using Map       = SessionMap<std::uint64_t>;
    using TimePoint = Map::TimePoint;

    Map map(2, std::chrono::seconds{10});
    TimePoint t0{};

    require(map.begin(1, 975, "conn-1", t0) == SessionInsertResult::Inserted, "first session not inserted");
    require(map.begin(1, 975, "duplicate", t0) == SessionInsertResult::Duplicate,
            "duplicate session replaced old entry");
    require(map.begin(2, 975, "conn-2", t0) == SessionInsertResult::Inserted, "second session not inserted");
    require(map.begin(3, 975, "conn-3", t0) == SessionInsertResult::CapacityExceeded,
            "pending cap not enforced");
    require(map.pendingCount() == 2, "pending count mismatch");

    auto pending = map.lookup(1, t0);
    require(pending.has_value() && pending->state == SessionState::Pending, "pending state missing");
    require(pending->connectionToken == "conn-1", "duplicate replaced the connection token");
    require(!map.markAuthenticated(1, "duplicate", t0 + std::chrono::seconds{1}),
            "wrong connection token authenticated the session");
    require(map.markAuthenticated(1, "conn-1", t0 + std::chrono::seconds{1}),
            "authentication transition failed");
    auto authenticated = map.lookup(1, t0 + std::chrono::seconds{1});
    require(authenticated.has_value() && authenticated->state == SessionState::Authenticated,
            "authenticated state missing");

    require(map.purgeExpired(t0 + std::chrono::seconds{11}) == 1, "pending TTL did not expire exactly one entry");
    require(map.contains(1, t0 + std::chrono::seconds{11}), "authenticated session expired with pending TTL");
    require(!map.contains(2, t0 + std::chrono::seconds{11}), "expired pending session remains");

    require(!map.markClosing(1, "duplicate", t0 + std::chrono::seconds{12}),
            "wrong connection token closed the session");
    require(map.markClosing(1, "conn-1", t0 + std::chrono::seconds{12}), "closing transition failed");
    auto closing = map.lookup(1, t0 + std::chrono::seconds{12});
    require(closing.has_value() && closing->state == SessionState::Closing, "closing state missing");
    require(!map.erase(1, "duplicate"), "wrong connection token erased the session");
    require(map.erase(1, "conn-1"), "closing session was not erased");
    require(map.size() == 0, "session cleanup left entries");

    Map reused(2, std::chrono::seconds{10});
    require(reused.begin(9, 975, "old", t0) == SessionInsertResult::Inserted,
            "old connection not inserted");
    require(reused.erase(9, "old"), "old connection not erased");
    require(reused.begin(9, 975, "new", t0 + std::chrono::seconds{1}) == SessionInsertResult::Inserted,
            "reused identity not inserted");
    require(!reused.erase(9, "old"), "late old close erased the new connection");
    auto current = reused.lookup(9, t0 + std::chrono::seconds{1});
    require(current.has_value() && current->connectionToken == "new",
            "reused identity lost the new connection token");

    Map concurrent(128, std::chrono::seconds{10});
    std::atomic_bool lifecycleFailed = false;
    std::vector<std::thread> workers;
    for (std::uint64_t worker = 0; worker < 8; ++worker) {
        workers.emplace_back([&concurrent, &lifecycleFailed, worker] {
            for (std::uint64_t i = 0; i < 32; ++i) {
                auto key = worker * 1000 + i;
                auto token = std::to_string(key);
                auto result = concurrent.begin(key, 975, token);
                if (result == SessionInsertResult::Inserted) {
                    if (!concurrent.markClosing(key, token) || !concurrent.erase(key, token)) {
                        lifecycleFailed.store(true, std::memory_order_relaxed);
                    }
                }
            }
        });
    }
    for (auto& worker : workers) {
        worker.join();
    }
    require(!lifecycleFailed.load(std::memory_order_relaxed), "concurrent lifecycle transition failed");
    require(concurrent.size() == 0, "concurrent cleanup left stale sessions");
}

} // namespace magicstar::tests
