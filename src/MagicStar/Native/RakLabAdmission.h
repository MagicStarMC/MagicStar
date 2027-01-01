#pragma once

#include "MagicStar/Runtime/P120Protocol.h"

#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <istream>
#include <optional>
#include <string>
#include <string_view>

namespace magicstar::lab {

// Go admits exactly one primary RequestNetworkSettings before a slot is claimed.
[[nodiscard]] constexpr bool usesFixedBatchCodec(std::string_view settings) noexcept {
    using namespace std::string_view_literals;
    if (settings.size() != 8 || !settings.starts_with("\xfe\x06\xc1\x01\0\0"sv)) return false;
    const auto protocol = (static_cast<unsigned char>(settings[6]) << 8) | static_cast<unsigned char>(settings[7]);
    return UsesFixedCompression(protocol);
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

struct NetherNetBinding {
    std::uint16_t port{};
    std::uint16_t portV6{19133};
    std::string address{"127.0.0.1"};
    std::string name{"Dedicated Server"};
    bool explicitLoopback{};

    // The legacy BDS owns its TCP signaling socket, so the compatibility
    // HTTP listener and the managed UDP listener share a second number.
    std::optional<std::uint16_t> joinPort(std::uint16_t requested) const noexcept {
        if (requested) {
            if (requested < 1024 || requested == port || requested == portV6) return {};
            return requested;
        }
        const int offset = port > 65532 ? -1 : 1;
        int candidate = port + 2 * offset;
        if (candidate < 1024) candidate = 19134;
        if (candidate == portV6) candidate += offset;
        if (candidate < 1024 || candidate > 65535) return {};
        return static_cast<std::uint16_t>(candidate);
    }
};

#if defined(MAGICSTAR_DUAL_FIXTURE)
#include "IsolatedDualBinding.inl"
#else
inline std::optional<NetherNetBinding> netherNetBinding(std::istream& properties) {
    std::string line;
    unsigned seen = 0;
    NetherNetBinding binding;
    while (std::getline(properties, line)) {
        const auto start = line.find_first_not_of(" \t");
        if (start == line.npos || line[start] == '#') continue;
        const auto key = std::string_view(line).substr(start, line.find_first_of(" \t=:", start) - start);
        unsigned bit{};
        if (key == "server-name") {
            constexpr std::string_view prefix = "server-name=";
            if (line.starts_with(prefix) && line.size() > prefix.size())
                binding.name = line.substr(prefix.size(), 256);
            continue;
        }
        if (key == "online-mode") bit = line == "online-mode=true" ? 1 : 0;
        else if (key == "allow-list") bit = (line == "allow-list=true" || line == "allow-list=false") ? 2 : 0;
        else if (key == "transport") bit = line == "transport=nethernet" ? 4 : 0;
        else if (key == "server-ip") {
            constexpr std::string_view prefix = "server-ip=";
            if (!line.starts_with(prefix)) return {};
            if (line.size() != prefix.size()) binding.address = line.substr(prefix.size());
            binding.explicitLoopback = line == "server-ip=127.0.0.1";
            bit = 16;
        } else if (key == "server-port" || key == "server-portv6") {
            const std::string_view prefix = key == "server-port" ? "server-port=" : "server-portv6=";
            if (!line.starts_with(prefix)) return {};
            const auto value = std::string_view(line).substr(prefix.size());
            if (value.empty() || value.front() == '0') return {};
            const auto end = value.data() + value.size();
            auto& port = key == "server-port" ? binding.port : binding.portV6;
            const auto parsed = std::from_chars(value.data(), end, port);
            if (parsed.ec != std::errc{} || parsed.ptr != end || !port) return {};
            bit = key == "server-port" ? 8 : 32;
        } else continue;
        if (!bit || (seen & bit)) return {};
        seen |= bit;
    }
    if (!properties.eof() || properties.bad() || (seen & 15) != 15) return {};
    return binding;
}
#endif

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
