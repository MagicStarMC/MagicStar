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

    Map inventorySessions;
    constexpr auto owner = 10;
    for (const auto protocol : {2168, 2193, 1001}) {
        require(inventorySessions.begin(owner, protocol, "departing", t0) == SessionInsertResult::Inserted,
                "departing inventory session not inserted");
        require(!inventorySessions.isAuthenticated(owner, "departing", protocol, t0),
                "pending session appeared authenticated");
        require(inventorySessions.markLoginForwarded(owner, "departing", protocol, t0),
                "departing inventory login not forwarded");
        require(!inventorySessions.isAuthenticated(owner, "departing", protocol, t0),
                "forwarded login appeared authenticated");
        require(inventorySessions.markAuthenticated(owner, "departing", t0),
                "departing inventory session not authenticated");
        require(inventorySessions.isAuthenticated(owner, "departing", protocol, t0),
                "current authenticated session not recognized");
        require(inventorySessions.markClosing(owner, "departing", t0),
                "departing inventory session not closed");
        require(!inventorySessions.isAuthenticated(owner, "departing", protocol, t0),
                "closing session appeared authenticated");
        require(inventorySessions.erase(owner, "departing"), "departing inventory session not erased");
        require(inventorySessions.begin(owner, protocol, "replacement", t0) == SessionInsertResult::Inserted,
                "replacement inventory session not inserted");
        require(inventorySessions.markAuthenticated(owner, "replacement", t0),
                "replacement inventory session not authenticated");
        require(!inventorySessions.isAuthenticated(owner, "departing", protocol, t0),
                "old token matched the authenticated replacement");
        require(!inventorySessions.isAuthenticated(owner, "replacement", 2225, t0),
                "wrong protocol matched the authenticated replacement");
        require(!inventorySessions.isAuthenticated(owner + 1, "replacement", protocol, t0),
                "wrong owner matched the authenticated replacement");
        require(inventorySessions.isAuthenticated(owner, "replacement", protocol, t0),
                "the authenticated replacement was not recognized");
        require(inventorySessions.erase(owner, "replacement"), "replacement inventory session not erased");
    }

    Map forwarded(1, std::chrono::seconds{10});
    require(forwarded.begin(20, 1001, "forwarded", t0) == SessionInsertResult::Inserted,
            "forwarded session not inserted");
    require(!forwarded.acceptsConnectionControl(20, "forwarded", 1001, t0),
            "pending negotiation accepted a player acknowledgement");
    require(!forwarded.markLoginForwarded(21, "forwarded", 1001, t0 + std::chrono::seconds{1}),
            "missing session accepted login forwarding");
    require(!forwarded.markLoginForwarded(20, "wrong", 1001, t0 + std::chrono::seconds{2}),
            "wrong token accepted login forwarding");
    require(!forwarded.markLoginForwarded(20, "forwarded", 975, t0 + std::chrono::seconds{3}),
            "wrong protocol accepted login forwarding");
    auto unchanged = forwarded.lookup(20, t0 + std::chrono::seconds{3});
    require(unchanged.has_value() && unchanged->state == SessionState::Pending
                && unchanged->lastSeen == t0,
            "failed login forwarding changed the session");
    auto forwardedAt = t0 + std::chrono::seconds{4};
    require(forwarded.markLoginForwarded(20, "forwarded", 1001, forwardedAt),
            "login forwarding transition failed");
    require(forwarded.acceptsConnectionControl(20, "forwarded", 1001, forwardedAt) &&
            !forwarded.isAuthenticated(20, "forwarded", 1001, forwardedAt) &&
            !forwarded.acceptsConnectionControl(21, "forwarded", 1001, forwardedAt) &&
            !forwarded.acceptsConnectionControl(20, "replacement", 1001, forwardedAt) &&
            !forwarded.acceptsConnectionControl(20, "forwarded", 975, forwardedAt),
            "connection control crossed a generation or granted gameplay");
    auto forwardedRecord = forwarded.lookup(20, forwardedAt);
    require(forwardedRecord.has_value() && forwardedRecord->state == SessionState::LoginForwarded
                && forwardedRecord->lastSeen == forwardedAt,
            "forwarded state or timestamp missing");
    require(forwarded.pendingCount() == 1, "forwarded session not counted against pending cap");
    require(forwarded.begin(21, 1001, "blocked", forwardedAt) == SessionInsertResult::CapacityExceeded,
            "forwarded session did not occupy pending capacity");
    require(!forwarded.markLoginForwarded(20, "forwarded", 1001, forwardedAt + std::chrono::seconds{1}),
            "forwarded session transitioned twice");
    auto repeated = forwarded.lookup(20, forwardedAt + std::chrono::seconds{1});
    require(repeated.has_value() && repeated->state == SessionState::LoginForwarded
                && repeated->lastSeen == forwardedAt,
            "repeated login forwarding changed the session");
    require(forwarded.contains(20, forwardedAt + std::chrono::seconds{9}),
            "forwarded session expired before refreshed TTL");
    require(!forwarded.acceptsConnectionControl(20, "forwarded", 1001, forwardedAt + std::chrono::seconds{10}) &&
            !forwarded.contains(20, forwardedAt + std::chrono::seconds{10}),
            "forwarded session survived exact TTL boundary");

    Map expiredAuthentication;
    require(expiredAuthentication.begin(22, 1001, "expired", t0) == SessionInsertResult::Inserted,
            "expiring authentication session not inserted");
    require(expiredAuthentication.markLoginForwarded(22, "expired", 1001, t0 + std::chrono::seconds{1}),
            "expiring authentication session not forwarded");
    require(!expiredAuthentication.markAuthenticated(22, "expired", t0 + std::chrono::seconds{11}),
            "expired forwarded session authenticated at the TTL boundary");
    require(!expiredAuthentication.contains(22, t0 + std::chrono::seconds{11}),
            "expired forwarded session survived failed authentication");

    Map expiredPending;
    require(expiredPending.begin(23, 975, "pending-expired", t0) == SessionInsertResult::Inserted,
            "expiring pending session not inserted");
    require(!expiredPending.markAuthenticated(23, "pending-expired", t0 + std::chrono::seconds{10}),
            "expired pending session authenticated at the TTL boundary");
    require(!expiredPending.contains(23, t0 + std::chrono::seconds{10}),
            "expired pending session survived failed authentication");

    Map netherNet;
    using namespace std::chrono_literals;
    require(netherNet.begin(24, 2259, "slow", t0) == SessionInsertResult::Inserted &&
            netherNet.begin(25, 2193, "rak", t0) == SessionInsertResult::Inserted &&
            netherNet.begin(26, 2259, "idle", t0) == SessionInsertResult::Inserted,
            "login timeout fixtures not inserted");
    require(!netherNet.contains(25, t0 + 10s), "RakNet login deadline changed");
    const auto loginAt = t0 + 15871ms;
    require(netherNet.markLoginForwarded(24, "slow", 2259, loginAt),
            "2259 login rejected after 15.871 seconds");
    require(!netherNet.isAuthenticated(24, "slow", 2259, loginAt) &&
            !netherNet.markAuthenticated(24, "slow", loginAt + 10s),
            "slow login extended the native authentication window");
    require(netherNet.contains(26, t0 + 30s - 1ms) &&
            !netherNet.markLoginForwarded(26, "idle", 2259, t0 + 30s),
            "2259 pending login deadline mismatch");
    Map bounded(1, 3s);
    require(bounded.begin(27, 2259, "limited", t0) == SessionInsertResult::Inserted &&
            !bounded.contains(27, t0 + 3s), "explicit login timeout ignored");

    Map forwardedAuth;
    require(forwardedAuth.begin(30, 1001, "auth", t0) == SessionInsertResult::Inserted,
            "authentication session not inserted");
    require(forwardedAuth.markLoginForwarded(30, "auth", 1001, t0 + std::chrono::seconds{1}),
            "authentication session not forwarded");
    require(forwardedAuth.markAuthenticated(30, "auth", t0 + std::chrono::seconds{2}),
            "forwarded p1001 session was not authenticated");
    require(forwardedAuth.acceptsConnectionControl(30, "auth", 1001, t0 + std::chrono::seconds{2}),
            "authenticated session lost access to player acknowledgements");
    auto authenticatedBeforeReject = forwardedAuth.lookup(30, t0 + std::chrono::seconds{2});
    require(!forwardedAuth.markLoginForwarded(30, "auth", 1001, t0 + std::chrono::seconds{3}),
            "authenticated session accepted login forwarding");
    auto authenticatedAfterReject = forwardedAuth.lookup(30, t0 + std::chrono::seconds{3});
    require(authenticatedBeforeReject.has_value() && authenticatedAfterReject.has_value()
                && authenticatedAfterReject->state == SessionState::Authenticated
                && authenticatedAfterReject->lastSeen == authenticatedBeforeReject->lastSeen,
            "rejected authenticated transition changed the session");

    Map closingReject;
    require(closingReject.begin(31, 1001, "closing", t0) == SessionInsertResult::Inserted,
            "closing session not inserted");
    require(closingReject.markClosing(31, "closing", t0 + std::chrono::seconds{1}),
            "closing session transition failed");
    require(!closingReject.acceptsConnectionControl(31, "closing", 1001, t0 + std::chrono::seconds{1}),
            "closing connection still accepted control");
    require(!closingReject.markLoginForwarded(31, "closing", 1001, t0 + std::chrono::seconds{2}),
            "closing session accepted login forwarding");
    auto closingAfterReject = closingReject.lookup(31, t0 + std::chrono::seconds{2});
    require(closingAfterReject.has_value() && closingAfterReject->state == SessionState::Closing
                && closingAfterReject->lastSeen == t0 + std::chrono::seconds{1},
            "rejected closing transition changed the session");

    Map forwardingRace;
    require(forwardingRace.begin(40, 1001, "race", t0) == SessionInsertResult::Inserted,
            "racing session not inserted");
    std::atomic_int forwardingWins = 0;
    std::vector<std::thread> forwardingWorkers;
    for (int i = 0; i < 16; ++i) {
        forwardingWorkers.emplace_back([&forwardingRace, &forwardingWins, t0] {
            if (forwardingRace.markLoginForwarded(40, "race", 1001, t0 + std::chrono::seconds{1})) {
                forwardingWins.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }
    for (auto& worker : forwardingWorkers) {
        worker.join();
    }
    require(forwardingWins.load(std::memory_order_relaxed) == 1,
            "concurrent login forwarding did not have exactly one winner");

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
