#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace magicstar::native {

std::optional<std::uint32_t> ReadLoadedPlayerBlockNetworkId(
    std::uint64_t runtimeId, const std::array<std::int32_t, 3>& coordinates);

}  // namespace magicstar::native
