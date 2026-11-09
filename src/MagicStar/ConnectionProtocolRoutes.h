#pragma once

#include <cstddef>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

namespace magicstar {

enum class ProtocolRouteInsertResult {
    Inserted,
    Duplicate,
    CapacityExceeded,
};

enum class ProtocolRouteState {
    AwaitingLogin,
    LoginPrepared,
    Routing,
    Closing,
};

struct ConnectionProtocolRoute {
    int protocol;
    ProtocolRouteState state;
};

// Routing metadata survives slow native auth/resource negotiation. It grants no admission or authentication.
class ConnectionProtocolRoutes {
public:
    static constexpr std::size_t kDefaultMaxConnections = 128;

    explicit ConnectionProtocolRoutes(std::size_t maxConnections = kDefaultMaxConnections)
    : mMaxConnections(maxConnections) {}

    [[nodiscard]] ProtocolRouteInsertResult bind(
        std::string const& ownerKey,
        std::string const& connectionToken,
        int protocol
    ) {
        std::scoped_lock lock(mMutex);
        if (mConnections.contains(ownerKey)) {
            return ProtocolRouteInsertResult::Duplicate;
        }
        if (mConnections.size() >= mMaxConnections) {
            return ProtocolRouteInsertResult::CapacityExceeded;
        }
        mConnections.emplace(ownerKey, Record{connectionToken, {protocol, ProtocolRouteState::AwaitingLogin}});
        return ProtocolRouteInsertResult::Inserted;
    }

    [[nodiscard]] bool activate(
        std::string const& ownerKey,
        std::string const& connectionToken,
        int expectedProtocol
    ) {
        std::scoped_lock lock(mMutex);
        auto entry = mConnections.find(ownerKey);
        if (entry == mConnections.end() || entry->second.connectionToken != connectionToken
            || entry->second.route.protocol != expectedProtocol
            || (entry->second.route.state != ProtocolRouteState::AwaitingLogin
                && entry->second.route.state != ProtocolRouteState::LoginPrepared)) {
            return false;
        }
        entry->second.route.state = ProtocolRouteState::Routing;
        return true;
    }

    [[nodiscard]] bool prepareLogin(
        std::string const& ownerKey,
        std::string const& connectionToken,
        int expectedProtocol
    ) {
        std::scoped_lock lock(mMutex);
        auto entry = mConnections.find(ownerKey);
        if (entry == mConnections.end() || entry->second.connectionToken != connectionToken
            || entry->second.route.protocol != expectedProtocol
            || entry->second.route.state != ProtocolRouteState::AwaitingLogin) { return false; }
        entry->second.route.state = ProtocolRouteState::LoginPrepared;
        return true;
    }

    [[nodiscard]] std::optional<ConnectionProtocolRoute> lookup(
        std::string const& ownerKey,
        std::string const& connectionToken
    ) const {
        std::scoped_lock lock(mMutex);
        auto entry = mConnections.find(ownerKey);
        if (entry == mConnections.end() || entry->second.connectionToken != connectionToken) {
            return std::nullopt;
        }
        return entry->second.route;
    }

    [[nodiscard]] bool markClosing(std::string const& ownerKey, std::string const& connectionToken) {
        std::scoped_lock lock(mMutex);
        auto entry = mConnections.find(ownerKey);
        if (entry == mConnections.end() || entry->second.connectionToken != connectionToken) {
            return false;
        }
        entry->second.route.state = ProtocolRouteState::Closing;
        return true;
    }

    [[nodiscard]] bool erase(std::string const& ownerKey, std::string const& connectionToken) {
        std::scoped_lock lock(mMutex);
        auto entry = mConnections.find(ownerKey);
        if (entry == mConnections.end() || entry->second.connectionToken != connectionToken) {
            return false;
        }
        mConnections.erase(entry);
        return true;
    }

    void clear() {
        std::scoped_lock lock(mMutex);
        mConnections.clear();
    }

    [[nodiscard]] bool empty() const {
        std::scoped_lock lock(mMutex);
        return mConnections.empty();
    }

private:
    struct Record {
        std::string connectionToken;
        ConnectionProtocolRoute route;
    };

    std::size_t const mMaxConnections;
    mutable std::mutex mMutex;
    std::unordered_map<std::string, Record> mConnections;
};

} // namespace magicstar
