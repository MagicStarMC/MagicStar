#pragma once

#include "MagicStar/Runtime/CompatibilityPolicy.h"
#include "MagicStar/Runtime/IngressConnections.h"
#include "MagicStar/Runtime/P120Protocol.h"

#include <memory>
#include <string_view>
#include <utility>

class BatchedNetworkPeer;

namespace magicstar::native {

// BDS still checks the signed Login request. This projection only gives its
// legacy Windows platform compatibility check the modern desktop enum.
[[nodiscard]] constexpr bool SupportsLegacyLoginUwp(int protocol) noexcept {
    return P120ReadinessBit(protocol) != 0 || packet_adapters::SupportsP121Uwp(protocol);
}

// The pinned reader borrows the exact frame returned by the peer, with the
// packet header already consumed. Never copy or dereference a saved buffer.
template<class Peer>
class PendingWindowsLogin {
    const char* buffer_ = nullptr;
    std::size_t size_ = 0;
    std::size_t offset_ = 0;
    std::weak_ptr<Peer> peer_;
    IngressSelection<Peer> route_;

public:
    void clear() noexcept {
        if (buffer_) *this = {};
    }

    void prepare(std::string_view frame, std::size_t offset, IngressSelection<Peer> const& route) {
        clear();
        // Frame ownership is independent of whether the platform enum needs translation.
        if (!CompatibilityPolicy::supports(route.protocol)) return;
        route_ = {route.protocol, route.sequence, {}, route.connection_identity};
        peer_ = route.peer;
        size_ = frame.size();
        offset_ = offset;
        buffer_ = frame.data();
    }

    [[nodiscard]] IngressSelection<Peer> take(std::string_view frame, std::size_t offset) noexcept {
        if (!buffer_) return {};
        auto pending = std::exchange(*this, {});
        if (frame.data() != pending.buffer_ || frame.size() != pending.size_ || offset != pending.offset_) return {};
        pending.route_.peer = pending.peer_.lock();
        return std::move(pending.route_);
    }
};

inline thread_local PendingWindowsLogin<BatchedNetworkPeer> pendingWindowsLogin;

// The decoder owns a temporary request. During the second structural check
// the handler already owns the exact request, so restrict the view to it.
class LoginPlatformScope {
    inline static thread_local LoginPlatformScope const* active_ = nullptr;
    LoginPlatformScope const* previous_;
    int protocol_;
    void const* request_;

public:
    explicit LoginPlatformScope(int protocol) noexcept
        : previous_(std::exchange(active_, this)), protocol_(protocol), request_(nullptr) {}
    LoginPlatformScope(int protocol, void const* request) noexcept
        : previous_(std::exchange(active_, this)), protocol_(request ? protocol : 0), request_(request) {}
    LoginPlatformScope(LoginPlatformScope const&) = delete;
    LoginPlatformScope& operator=(LoginPlatformScope const&) = delete;
    ~LoginPlatformScope() { active_ = previous_; }

    [[nodiscard]] static bool translatesUwp(void const* request) noexcept {
        return active_ && SupportsLegacyLoginUwp(active_->protocol_) &&
               (!active_->request_ || active_->request_ == request);
    }
};

} // namespace magicstar::native
