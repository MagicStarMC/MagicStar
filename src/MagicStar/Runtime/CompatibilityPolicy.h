#pragma once

#include "MagicStar/PacketAdapters/P121/P121Protocol.h"

#include <algorithm>
#include <vector>

namespace magicstar {

struct CompatibilityPolicy {
    bool enable121 = true;
    bool enable126 = true;
    std::vector<int> disabledProtocols;

    [[nodiscard]] static constexpr bool supports(int protocol, int host = 2225) noexcept {
        return protocol != host && (packet_adapters::P121ReadinessBit(protocol) != 0 || supports126(protocol));
    }

    [[nodiscard]] bool allows(int protocol, int host = 2225) const noexcept {
        const bool enabled = packet_adapters::P121ReadinessBit(protocol) != 0 ? enable121 : enable126;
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
