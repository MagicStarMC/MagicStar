#pragma once

#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/Runtime/P120Protocol.h"

#include <algorithm>
#include <vector>

namespace magicstar {

struct CompatibilityPolicy {
    bool enable121 = true;
    bool enable126 = true;
    std::vector<int> disabledProtocols;
    bool enable120 = true;

    [[nodiscard]] static constexpr bool supports(int protocol, int host = 2225) noexcept {
        return protocol != host && (P120ReadinessBit(protocol) || packet_adapters::P121ReadinessBit(protocol) ||
                                    supports126(protocol));
    }

    [[nodiscard]] bool allows(int protocol, int host = 2225) const noexcept {
        const bool enabled = P120ReadinessBit(protocol) ? enable120 :
                             packet_adapters::P121ReadinessBit(protocol) ? enable121 : enable126;
        return enabled && supports(protocol, host) &&
               std::find(disabledProtocols.begin(), disabledProtocols.end(), protocol) == disabledProtocols.end();
    }

    // Intersect this mask with the bootstrap self-checks before publishing readiness.
    [[nodiscard]] unsigned allowed121Mask() const noexcept {
        unsigned mask = 0;
        for (const int protocol : packet_adapters::kP121SupportedProtocols) {
            if (allows(protocol)) mask |= packet_adapters::P121ReadinessBit(protocol);
        }
        return mask;
    }

private:
    [[nodiscard]] static constexpr bool supports126(int protocol) noexcept {
        return protocol == 924 || protocol == 944 || protocol == 975 || protocol == 1001 ||
               protocol == 2168 || protocol == 2193 || protocol == 2225 || protocol == 2259;
    }
};

} // namespace magicstar
