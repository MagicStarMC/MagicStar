#pragma once

#include "MagicStar/ProtocolRegistry.h"

#include <chrono>
#include <stdexcept>
#include <string>

namespace {
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error("line " + std::to_string(__LINE__) + ": " #expr); } while (false)

void sessionMap() {
    using namespace std::chrono_literals;
    using namespace magicstar;
    constexpr int kClientProtocol = 2225;
    using Map = SessionMap<int, int>;
    constexpr auto inserted = SessionInsertResult::Inserted;
    const auto now = Map::TimePoint{} + 60s;
    constexpr int native = ProtocolRegistry::kCanonicalProtocol;
    static_assert(native == 1001 || native == 2168 || native == 2193);
    Map sessions(2, 10s);
    CHECK(sessions.begin(1, native, 11, now) == inserted);
    CHECK(sessions.begin(2, kClientProtocol, 22, now) == inserted);
    CHECK(sessions.begin(3, native, 33, now) == SessionInsertResult::CapacityExceeded);
    CHECK(!sessions.markAuthenticated(2, 22, native, now));
    CHECK(!sessions.markAuthenticated(2, 22, kClientProtocol, now));
    CHECK(sessions.markAuthenticated(1, 11, native, now));
    CHECK(sessions.markLoginForwarded(2, 22, kClientProtocol, now + 9s));
    CHECK(!sessions.markAuthenticated(2, 22, native, now + 9s));
    CHECK(!sessions.markAuthenticated(2, 33, kClientProtocol, now + 9s));
    CHECK(sessions.purgeExpired(now + 10s) == 0);
    CHECK(sessions.markAuthenticated(2, 22, kClientProtocol, now + 11s));
    CHECK(sessions.isAuthenticated(2, 22, kClientProtocol, now + 30s));
    CHECK(!sessions.isAuthenticated(2, 11, kClientProtocol, now + 30s));
    CHECK(sessions.pendingCount() == 0);
    CHECK(sessions.begin(3, native, 33, now + 35s) == inserted);
    CHECK(sessions.begin(4, native, 44, now + 33s) == inserted);
    CHECK(sessions.purgeExpired(now + 42s) == 0);
    CHECK(sessions.purgeExpired(now + 43s) == 1);
    CHECK(!sessions.contains(4, now + 43s));
    CHECK(!sessions.markAuthenticated(3, 33, native, now + 45s));
    CHECK(sessions.size() == 2);
    CHECK(sessions.markClosing(2, 22, now + 46s));
    CHECK(!sessions.isAuthenticated(2, 22, kClientProtocol, now + 46s));
    CHECK(sessions.erase(2, 22));
    CHECK(sessions.begin(2, kClientProtocol, 77, now + 47s) == inserted);
    CHECK(!sessions.markLoginForwarded(2, 22, kClientProtocol, now + 47s));
    CHECK(sessions.markLoginForwarded(2, 77, kClientProtocol, now + 48s));
    CHECK(sessions.purgeExpired(now + 57s) == 0);
    CHECK(sessions.purgeExpired(now + 58s) == 1);
    CHECK(sessions.isAuthenticated(1, 11, native, now + 500s));
    sessions.clear();
    CHECK(sessions.size() == 0);
    Map immediate(1, -1s);
    CHECK(immediate.begin(1, native, 11, now) == inserted);
    CHECK(immediate.purgeExpired(now) == 1);
}
} // namespace
