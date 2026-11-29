#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "MagicStar/PacketAdapters/P2168/P2168PlayerRequests.h"

namespace magicstar::packet_adapters {

inline constexpr std::size_t kP2193MaxDataStoreUpdates = 500;
inline constexpr std::size_t kP2193MaxDataDrivenScreenIdBytes = 500;

[[nodiscard]] constexpr bool IsP2193DataDrivenUiRequest(std::uint32_t id) {
    return id == 332 || id == 343;
}

[[nodiscard]] inline bool ValidateP2193DataDrivenUiRequest(std::uint32_t id, std::string_view body) {
    // Keep the complete frame for the native handlers that own the store and form state.
    return IsP2193DataDrivenUiRequest(id) && ValidateP2168PlayerRequest(id, body, 0);
}

// These notifications use the shared native grammar, including the recursive
// store values, optional form identifiers and unsigned texture transition ticks.
[[nodiscard]] constexpr bool IsP2193DataDrivenUiNotification(std::uint32_t id) {
    switch (id) {
    case 330: // ClientboundDataStore
    case 333: // ClientboundDataDrivenUIShowScreen
    case 334: // ClientboundDataDrivenUICloseScreen
    case 335: // ClientboundDataDrivenUIReload
    case 336: // ClientboundTextureShift
        return true;
    default:
        return false;
    }
}

} // namespace magicstar::packet_adapters
