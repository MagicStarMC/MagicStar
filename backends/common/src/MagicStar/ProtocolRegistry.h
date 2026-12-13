#pragma once

#include "MagicStar/BackendProfile.h"

#include <chrono>
#include <cstddef>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace magicstar {

struct ProtocolDescriptor {
    int             id;
    std::string_view gameVersion;
    bool            enabled;
};

class ProtocolRegistry {
public:
    static constexpr int kCanonicalProtocol = backend::kProtocol;

    [[nodiscard]] std::optional<ProtocolDescriptor> find(int protocol) const noexcept;
    [[nodiscard]] bool isKnown(int protocol) const noexcept;
    [[nodiscard]] bool isEnabled(int protocol) const noexcept;
    [[nodiscard]] int canonicalProtocol() const noexcept { return kCanonicalProtocol; }
};

enum class SessionState {
    Pending,
    Authenticated,
    Closing,
    LoginForwarded,
};

enum class SessionInsertResult {
    Inserted,
    Duplicate,
    CapacityExceeded,
};

template <
    typename Key,
    typename Token = std::string,
    typename Hash = std::hash<Key>,
    typename Equal = std::equal_to<Key>
>
class SessionMap {
public:
    using Clock     = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;

    static constexpr std::size_t kDefaultMaxPending = 128;
    static constexpr auto kDefaultPendingTtl = std::chrono::seconds{10};

    struct Record {
        int         protocol;
        SessionState state;
        TimePoint   lastSeen;
        Token       connectionToken;
    };

    explicit SessionMap(
        std::size_t maxPending = kDefaultMaxPending,
        std::chrono::seconds pendingTtl = kDefaultPendingTtl
    )
    : mMaxPending(maxPending),
      mPendingTtl(pendingTtl < std::chrono::seconds::zero() ? std::chrono::seconds::zero() : pendingTtl) {}

    SessionMap(SessionMap const&)            = delete;
    SessionMap& operator=(SessionMap const&) = delete;

    [[nodiscard]] SessionInsertResult begin(
        Key const& key,
        int protocol,
        Token connectionToken,
        TimePoint now = Clock::now()
    ) {
        std::scoped_lock lock(mMutex);
        purgeExpiredLocked(now);

        if (mSessions.find(key) != mSessions.end()) {
            return SessionInsertResult::Duplicate;
        }
        if (pendingCountLocked() >= mMaxPending) {
            return SessionInsertResult::CapacityExceeded;
        }

        mSessions.emplace(
            key,
            Record{protocol, SessionState::Pending, now, std::move(connectionToken)}
        );
        notePendingLocked(now);
        return SessionInsertResult::Inserted;
    }

    [[nodiscard]] bool markAuthenticated(
        Key const& key,
        Token const& connectionToken,
        int expectedProtocol,
        TimePoint now = Clock::now()
    ) {
        std::scoped_lock lock(mMutex);
        purgeExpiredLocked(now);

        // Only a native LoginSuccess after forwarding the login may promote a reverse
        // session. The generic PlayerConnect event is for the canonical protocol only.
        auto it = mSessions.find(key);
        if (it == mSessions.end() || it->second.connectionToken != connectionToken
            || it->second.protocol != expectedProtocol || it->second.state == SessionState::Closing
            || (expectedProtocol != ProtocolRegistry::kCanonicalProtocol
                && it->second.state != SessionState::LoginForwarded)) {
            return false;
        }
        it->second.state    = SessionState::Authenticated;
        it->second.lastSeen = now;
        return true;
    }

    [[nodiscard]] bool markLoginForwarded(
        Key const& key,
        Token const& connectionToken,
        int expectedProtocol,
        TimePoint now = Clock::now()
    ) {
        std::scoped_lock lock(mMutex);
        purgeExpiredLocked(now);

        auto it = mSessions.find(key);
        if (it == mSessions.end() || it->second.connectionToken != connectionToken
            || it->second.protocol != expectedProtocol || it->second.state != SessionState::Pending) {
            return false;
        }
        it->second.state    = SessionState::LoginForwarded;
        it->second.lastSeen = now;
        notePendingLocked(now);
        return true;
    }

    [[nodiscard]] bool markClosing(
        Key const& key,
        Token const& connectionToken,
        TimePoint now = Clock::now()
    ) {
        std::scoped_lock lock(mMutex);
        auto it = mSessions.find(key);
        if (it == mSessions.end() || it->second.connectionToken != connectionToken) {
            return false;
        }
        it->second.state    = SessionState::Closing;
        it->second.lastSeen = now;
        return true;
    }

    [[nodiscard]] bool erase(Key const& key, Token const& connectionToken) {
        std::scoped_lock lock(mMutex);
        auto it = mSessions.find(key);
        if (it == mSessions.end() || it->second.connectionToken != connectionToken) {
            return false;
        }
        mSessions.erase(it);
        return true;
    }

    void clear() {
        std::scoped_lock lock(mMutex);
        mSessions.clear();
        mOldestPending.reset();
    }

    [[nodiscard]] std::optional<Record> lookup(Key const& key, TimePoint now = Clock::now()) {
        std::scoped_lock lock(mMutex);
        purgeExpiredLocked(now);
        auto it = mSessions.find(key);
        if (it == mSessions.end()) {
            return std::nullopt;
        }
        return it->second;
    }

    [[nodiscard]] bool isAuthenticated(
        Key const& key,
        Token const& connectionToken,
        int expectedProtocol,
        TimePoint now = Clock::now()
    ) {
        std::scoped_lock lock(mMutex);
        purgeExpiredLocked(now);
        const auto it = mSessions.find(key);
        return it != mSessions.end() && it->second.state == SessionState::Authenticated
            && it->second.protocol == expectedProtocol && it->second.connectionToken == connectionToken;
    }

    [[nodiscard]] bool contains(Key const& key, TimePoint now = Clock::now()) {
        return lookup(key, now).has_value();
    }

    [[nodiscard]] std::size_t purgeExpired(TimePoint now = Clock::now()) {
        std::scoped_lock lock(mMutex);
        return purgeExpiredLocked(now);
    }

    [[nodiscard]] std::size_t size() const {
        std::scoped_lock lock(mMutex);
        return mSessions.size();
    }

    [[nodiscard]] std::size_t pendingCount() const {
        std::scoped_lock lock(mMutex);
        return pendingCountLocked();
    }

private:
    static bool isPreAuth(SessionState state) {
        return state == SessionState::Pending || state == SessionState::LoginForwarded;
    }

    std::size_t pendingCountLocked() const {
        std::size_t count = 0;
        for (auto const& [key, record] : mSessions) {
            (void)key;
            if (isPreAuth(record.state)) {
                ++count;
            }
        }
        return count;
    }

    // A conservative lower bound: erasing, closing or authenticating the oldest
    // pending record can cause one early scan, never a delay in expiring a session.
    void notePendingLocked(TimePoint seen) {
        if (!mOldestPending || seen < *mOldestPending) mOldestPending = seen;
    }

    std::size_t purgeExpiredLocked(TimePoint now) {
        if (!mOldestPending || now < *mOldestPending || now - *mOldestPending < mPendingTtl) return 0;
        mOldestPending.reset();
        std::size_t removed = 0;
        for (auto it = mSessions.begin(); it != mSessions.end();) {
            auto const& record = it->second;
            bool expired = isPreAuth(record.state)
                && now >= record.lastSeen
                && now - record.lastSeen >= mPendingTtl;
            if (expired) {
                it = mSessions.erase(it);
                ++removed;
            } else {
                if (isPreAuth(record.state)) notePendingLocked(record.lastSeen);
                ++it;
            }
        }
        return removed;
    }

    mutable std::mutex mMutex;
    std::unordered_map<Key, Record, Hash, Equal> mSessions;
    std::size_t                                mMaxPending;
    std::chrono::seconds                       mPendingTtl;
    std::optional<TimePoint>                   mOldestPending;
};

} // namespace magicstar
