#pragma once

#include <array>

namespace magicstar {

inline constexpr std::array kP120Protocols{622, 630, 649, 662, 671};

[[nodiscard]] constexpr unsigned P120ReadinessBit(int protocol) noexcept {
    for (unsigned i = 0; i < kP120Protocols.size(); ++i)
        if (protocol == kP120Protocols[i]) return 1u << i;
    return 0;
}

} // namespace magicstar
