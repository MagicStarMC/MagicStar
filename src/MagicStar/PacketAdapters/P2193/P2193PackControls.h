#pragma once

#include "MagicStar/PacketAdapters/P2168/P2168PlayerRequests.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace magicstar::packet_adapters {

// The current primary login can send these while resource exchange is open or
// confirmed. The native handler owns validation and exchange ordering.
[[nodiscard]] constexpr bool IsP2193EarlyPackControlRequest(std::uint32_t id) {
    return id == 323 || id == 340;
}

// Pack settings depend on the authenticated player after StartGame and spawn.
[[nodiscard]] constexpr bool IsP2193PlayPackControlRequest(std::uint32_t id) {
    return id == 329;
}

[[nodiscard]] inline bool ValidateP2193PackControlRequest(std::uint32_t id, std::string_view body) {
    switch (id) {
    case 323: // UpdateClientOptions
        return ValidateP2168ClientOptions(body);
    case 340: // ResourcePacksReadyForValidation
        return body.empty();
    case 329: { // ServerboundPackSettingChange
        if (ValidateP2168PlayerRequest(id, body, 0)) return true;

        // String lists start in 2193 and share the scalar form's name limit
        // and inspection budget. The native handler resolves the pack UUID.
        constexpr std::size_t kBodyBudget = 1024 * 1024;
        constexpr std::size_t kMaxSettingNameBytes = 128;
        if (body.size() > kBodyBudget) return false;

        detail::P2225InventoryCursor cursor(body);
        cursor.take(16);
        if (cursor.slice().size() > kMaxSettingNameBytes || cursor.var32() != 3) return false;
        const auto count = cursor.var32();
        if (!cursor.countFits(count, 1)) return false;
        for (std::uint32_t i = 0; i < count; ++i) {
            cursor.slice();
            if (!cursor.valid()) return false;
        }
        return cursor.finished();
    }
    default:
        return false;
    }
}

[[nodiscard]] constexpr bool IsP2193PackControlNotification(std::uint32_t id) {
    return id == 191; // FeatureRegistry
}

[[nodiscard]] constexpr bool ValidateP2193PackControlNotification(std::uint32_t id, std::string_view body) {
    // Feature payloads carry generation definitions whose semantics depend on
    // the target, so only the native empty registry is eligible.
    return IsP2193PackControlNotification(id) && body.size() == 1 && body.front() == '\0';
}

} // namespace magicstar::packet_adapters
