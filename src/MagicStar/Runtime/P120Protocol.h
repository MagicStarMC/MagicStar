#pragma once

#include <array>
#include <string_view>

namespace magicstar {

// Keep the original five mask positions stable for existing native lanes.
inline constexpr std::array kP120Protocols{622, 630, 649, 662, 671, 589, 594, 618};

[[nodiscard]] constexpr std::string_view P120GameVersion(int protocol) noexcept {
    switch (protocol) {
    case 589: return "1.20.0";
    case 594: return "1.20.10";
    case 618: return "1.20.30";
    case 622: return "1.20.40";
    case 630: return "1.20.50";
    case 649: return "1.20.60";
    case 662: return "1.20.70";
    case 671: return "1.20.80";
    default: return {};
    }
}

[[nodiscard]] constexpr unsigned P120ReadinessBit(int protocol) noexcept {
    for (unsigned i = 0; i < kP120Protocols.size(); ++i)
        if (protocol == kP120Protocols[i]) return 1u << i;
    return 0;
}

[[nodiscard]] constexpr bool UsesFixedCompression(int protocol) noexcept {
    return protocol < 649 && P120ReadinessBit(protocol);
}

} // namespace magicstar
