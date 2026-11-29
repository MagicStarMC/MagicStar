#pragma once

#include "MagicStar/PacketAdapters/P2168/P2168PlayerRequests.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace magicstar::packet_adapters {

[[nodiscard]] constexpr bool IsP2193PlayerControlRequest(std::uint32_t id) {
    switch (id) {
    case 34:  // BlockPickRequest
    case 35:  // EntityPickRequest
    case 48:  // PlayerHotbar
    case 64:  // SimpleEvent
    case 68:  // MapInfoRequest
    case 75:  // ShowCredits completion
    case 139: // MultiplayerSettings
    case 140: // SettingsCommand
    case 141: // AnvilDamage
    case 306: // ToggleCrafterSlotRequest
        return true;
    default:
        return false;
    }
}

// The native handlers resolve the referenced objects and authorize the action.
[[nodiscard]] inline bool ValidateP2193PlayerControlRequest(
    std::uint32_t id, std::string_view body, std::uint64_t playerRuntimeId) {
    if (!IsP2193PlayerControlRequest(id) || (id == 75 && playerRuntimeId == 0)) {
        return false;
    }
    if (id == 68) {
        // The 2193 map codec bounds the pixel list by the map dimensions.
        constexpr std::uint32_t kMapPixelLimit = 128 * 128;
        std::size_t offset = 0;
        if (!wire::readVarUInt<std::uint64_t>(body, offset)) return false;
        const auto pixels = body.substr(offset);
        if (pixels.size() < 4 || wire::little32(pixels) > kMapPixelLimit) return false;
    }
    return ValidateP2168PlayerRequest(id, body, playerRuntimeId);
}

[[nodiscard]] constexpr bool IsP2193PlayerControlNotification(std::uint32_t id) {
    switch (id) {
    case 64:  // SimpleEvent
    case 75:  // ShowCredits
    case 139: // MultiplayerSettings
    case 155: // DebugInfo
        return true;
    default:
        return false;
    }
}

[[nodiscard]] inline bool ValidateP2193PlayerControlNotification(
    std::uint32_t id, std::string_view body, std::uint64_t playerRuntimeId) {
    switch (id) {
    case 64:
        // The server can also send the neutral SimpleEvent action.
        return body.size() == 2 && body[1] == '\0' &&
               static_cast<std::uint8_t>(body[0]) <= 3;
    case 75: {
        std::size_t offset = 0;
        const auto runtime = wire::readVarUInt<std::uint64_t>(body, offset);
        if (playerRuntimeId == 0 || !runtime || *runtime != playerRuntimeId) return false;
        detail::P2225InventoryCursor cursor(body.substr(offset));
        const auto status = cursor.signed32();
        return cursor.finished() && (status == 0 || status == 1);
    }
    case 139:
        return ValidateP2168PlayerRequest(id, body, playerRuntimeId);
    case 155:
        return ValidateP2168PlayerServiceRequest(id, body);
    default:
        return false;
    }
}

} // namespace magicstar::packet_adapters
