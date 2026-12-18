#pragma once

#include <array>
#include <string_view>

namespace magicstar::packet_adapters {

enum class P121BootstrapLayout {
    Unreviewed,
    LegacyNbt,
    OptionalBiomeId,
    SporesWithDeathTick,
    SnowWithDeathTick,
    Snow
};

struct P121Release {
    int protocol;
    std::string_view gameVersion;
    P121BootstrapLayout bootstrap = P121BootstrapLayout::Unreviewed;
};

inline constexpr std::array kP121Releases{
    P121Release{685, "1.21.0", P121BootstrapLayout::LegacyNbt},
    P121Release{686, "1.21.2", P121BootstrapLayout::LegacyNbt},
    P121Release{712, "1.21.20", P121BootstrapLayout::LegacyNbt},
    P121Release{729, "1.21.30", P121BootstrapLayout::LegacyNbt},
    P121Release{748, "1.21.40", P121BootstrapLayout::LegacyNbt},
    P121Release{766, "1.21.50", P121BootstrapLayout::LegacyNbt},
    P121Release{776, "1.21.60", P121BootstrapLayout::LegacyNbt},
    P121Release{786, "1.21.70", P121BootstrapLayout::LegacyNbt},
    P121Release{800, "1.21.80", P121BootstrapLayout::OptionalBiomeId},
    P121Release{818, "1.21.90", P121BootstrapLayout::OptionalBiomeId},
    P121Release{819, "1.21.93", P121BootstrapLayout::OptionalBiomeId},
    P121Release{827, "1.21.100", P121BootstrapLayout::SporesWithDeathTick},
    P121Release{844, "1.21.111", P121BootstrapLayout::SnowWithDeathTick},
    P121Release{859, "1.21.120", P121BootstrapLayout::SnowWithDeathTick},
    P121Release{860, "1.21.124", P121BootstrapLayout::SnowWithDeathTick},
    P121Release{898, "1.21.130", P121BootstrapLayout::Snow},
};

[[nodiscard]] constexpr const P121Release* FindP121Release(int protocol) noexcept {
    for (const auto& release : kP121Releases)
        if (release.protocol == protocol) return &release;
    return nullptr;
}

[[nodiscard]] constexpr P121BootstrapLayout P121BootstrapFor(int protocol) noexcept {
    const auto* release = FindP121Release(protocol);
    return release ? release->bootstrap : P121BootstrapLayout::Unreviewed;
}

inline constexpr std::array kP121SupportedProtocols{
    685, 686, 712, 729, 748, 766, 776, 786, 800, 818, 819, 827, 844, 859, 860, 898};

[[nodiscard]] constexpr unsigned P121ReadinessBit(int protocol) noexcept {
    for (unsigned i = 0; i < kP121SupportedProtocols.size(); ++i)
        if (kP121SupportedProtocols[i] == protocol) return 1U << i;
    return 0;
}

[[nodiscard]] constexpr bool P121EmbedsItemRegistry(int protocol) noexcept {
    return protocol < 776 && P121ReadinessBit(protocol) != 0;
}

[[nodiscard]] constexpr bool IsP1219xProtocol(int protocol) noexcept {
    return protocol == 818 || protocol == 819;
}

// Platform compatibility is independent of the login envelope and disconnect layout.
inline constexpr unsigned kP121UwpProtocols = [] {
    unsigned mask = 0;
    for (const auto protocol : kP121SupportedProtocols) mask |= P121ReadinessBit(protocol);
    return mask;
}();

[[nodiscard]] constexpr bool SupportsP121Uwp(int protocol) noexcept {
    return (kP121UwpProtocols & P121ReadinessBit(protocol)) != 0;
}

} // namespace magicstar::packet_adapters
