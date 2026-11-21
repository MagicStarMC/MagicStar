#pragma once

#include "MagicStar/Common/PacketCursor.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace magicstar {

struct P2193DimensionChange {
    std::optional<std::uint32_t> loadingScreenId;
};

[[nodiscard]] inline std::optional<P2193DimensionChange>
ReadP2193DimensionChange(std::string_view body) {
    packet_adapters::detail::PacketCursor cursor(body);
    const auto dimension = cursor.signed32();
    for (unsigned index = 0; index < 3; ++index) cursor.finiteFloat();
    cursor.boolean(); // Respawn
    P2193DimensionChange change;
    if (cursor.boolean()) change.loadingScreenId = cursor.little32();
    if (!cursor.finished() || dimension < 0 || dimension > 2) return std::nullopt;
    return change;
}

class P2193DimensionTransition {
public:
    void publish(const P2193DimensionChange& change) {
        mLoadingScreenId = change.loadingScreenId;
    }

    [[nodiscard]] bool acceptLoadingScreen(
        std::int32_t type, std::optional<std::uint32_t> id
    ) {
        // BDS accepts the bootstrap without an ID. For a dimension change the
        // acknowledgement must name the outstanding screen on this generation.
        if (type < 1 || type > 2 || id != mLoadingScreenId) return false;
        if (type == 2) mLoadingScreenId.reset();
        return true;
    }

private:
    std::optional<std::uint32_t> mLoadingScreenId;
};

} // namespace magicstar
