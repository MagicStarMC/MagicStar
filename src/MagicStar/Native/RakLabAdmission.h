#pragma once

#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <istream>
#include <optional>
#include <string>
#include <string_view>

namespace magicstar::lab {

// Go admits exactly one primary RequestNetworkSettings before a slot is
// claimed. Only these two requests negotiate a fixed codec for every batch.
[[nodiscard]] constexpr bool usesFixedBatchCodec(std::string_view settings) noexcept {
    using namespace std::string_view_literals;
    return settings == "\xfe\x06\xc1\x01\x00\x00\x02\x6e"sv ||  // 622
           settings == "\xfe\x06\xc1\x01\x00\x00\x02\x76"sv;    // 630
}

// BDS may retain the closed connection until a later runEvents pass. Never
// send a second loss notification or reuse the slot while it is draining.
class RakCloseDrain {
    using Clock = std::chrono::steady_clock;
    Clock::time_point deadline{};

public:
    enum class Action { Notify, Wait, Quarantine };
    Action advance(Clock::time_point now) {
        if (deadline == Clock::time_point{}) {
            deadline = now + std::chrono::seconds(5);
            return Action::Notify;
        }
        return now < deadline ? Action::Wait : Action::Quarantine;
    }
};

inline std::optional<std::uint16_t> labServerPort(std::istream& properties) {
    std::string line;
    unsigned seen = 0;
    std::uint16_t port = 0;
    while (std::getline(properties, line)) {
        const auto start = line.find_first_not_of(" \t");
        if (start == line.npos || line[start] == '#') continue;
        const auto key = std::string_view(line).substr(start, line.find_first_of(" \t=:", start) - start);
        unsigned bit{};
        if (key == "online-mode") bit = line == "online-mode=true" ? 1 : 0;
        else if (key == "allow-list") bit = line == "allow-list=true" ? 2 : 0;
        else if (key == "transport") bit = line == "transport=nethernet" ? 4 : 0;
        else if (key == "server-port") {
            constexpr std::string_view prefix = "server-port=";
            if (!line.starts_with(prefix)) return {};
            const auto value = std::string_view(line).substr(prefix.size());
            if (value.empty() || value.front() == '0') return {};
            const auto end = value.data() + value.size();
            const auto parsed = std::from_chars(value.data(), end, port);
            if (parsed.ec != std::errc{} || parsed.ptr != end || !port) return {};
            bit = 8;
        } else continue;
        if (!bit || (seen & bit)) return {};
        seen |= bit;
    }
    if (!properties.eof() || properties.bad() || seen != 15) return {};
    return port;
}

// Shutdown may race the return from MSListen. Whichever side observes both
// the token and the stop request is responsible for retiring it exactly once.
class ListenerLifetime {
    std::atomic<bool> sealed{};
    std::atomic<uint64_t> published{};

public:
    bool closed() const noexcept { return sealed.load(); }
    uint64_t token() const noexcept { return published.load(); }
    void seal(auto stop) noexcept {
        sealed = true;
        if (auto token = published.exchange(0)) stop(token);
    }
    bool publish(uint64_t token, auto stop) noexcept {
        published.store(token);
        if (token && !closed()) return true;
        seal(stop);
        return false;
    }
};
}
