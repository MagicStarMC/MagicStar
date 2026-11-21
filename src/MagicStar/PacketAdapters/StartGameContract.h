#pragma once

#include <cstddef>

namespace magicstar::packet_adapters {

enum class StartGameConversionStatus {
    Converted,
    InvalidCanonicalBody,
    UnsupportedWorld,
    CapacityExceeded,
    UnsupportedPalette,
};

// Bound local StartGame allocations independently of the wire format.
inline constexpr std::size_t kStartGameBodyBudget = 8U * 1024U * 1024U;

} // namespace magicstar::packet_adapters
