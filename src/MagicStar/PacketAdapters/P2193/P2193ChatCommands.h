#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/P975/P975AvailableCommands.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerChat.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerRequests.h"
#include "MagicStar/PacketAdapters/P2225/P2225CommandEditors.h"
#include "MagicStar/PacketAdapters/P2225/P2225TextReader.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool IsP2193ChatCommandRequest(std::uint32_t id) {
    return id == 9 || id == 77; // Text and CommandRequest
}

[[nodiscard]] inline bool ValidateP2193ChatCommandRequest(std::uint32_t id, std::string_view body) {
    // The authenticated primary connection supplies the player identity.
    // The native handler supplies command permissions and parses the version.
    switch (id) {
    case 9:
        return ValidateP2168PlayerChat(body);
    case 77:
        return ValidateP2168PlayerRequest(id, body, 0);
    default:
        return false;
    }
}

[[nodiscard]] inline bool IsP2193ChatCommandNotification(std::uint32_t id) {
    switch (id) {
    case 9:   // Text
    case 76:  // AvailableCommands
    case 79:  // CommandOutput
    case 114: // UpdateSoftEnum
        return true;
    default:
        return false;
    }
}

namespace detail {

inline void SkipP2193CommandStrings(PacketCursor& cursor, std::uint32_t count) {
    for (std::uint32_t index = 0; index < count && cursor.valid(); ++index) {
        cursor.string();
    }
}

[[nodiscard]] inline bool ProjectP2193CommandSymbol(std::uint32_t symbol, std::uint32_t& target) {
    target = symbol;
    switch (symbol & ~0xfffffU) {
    case 0x100000U: {
        const auto type = symbol & 0xfffffU;
        return type <= 94;
    }
    case 0x300000U:  // Fixed enum
    case 0x1000000U: // Suffix
    case 0x4100000U: // Soft enum
    case 0x8100000U: // Chained command
        return true;
    default:
        return false;
    }
}

[[nodiscard]] inline bool ValidateP2193SoftEnumUpdate(std::string_view body) {
    PacketCursor cursor(body);
    cursor.string();
    SkipP2193CommandStrings(cursor, cursor.count(cursor.var32(), 1));
    const auto action = cursor.byte();
    return cursor.finished() && action <= 2; // Add, remove and replace.
}

} // namespace detail

[[nodiscard]] inline bool ConvertP2225ChatCommandNotificationToP2193(
    std::uint32_t id, std::string_view body, std::string& output) {
    // Limit inspection work independently of individual native field limits.
    if (body.size() > kAvailableCommandsBodyBudget) return false;
    bool valid;
    switch (id) {
    case 9:
        valid = detail::ReadText(body, detail::TextLayout::Fixed2225).has_value();
        break;
    case 76:
        return ConvertLegacyAvailableCommands<detail::ProjectP2193CommandSymbol>(body, output) ==
               P975AvailableCommandsConversionStatus::Converted;
    case 79:
        valid = detail::ValidatePlayerCommandOutput(body);
        break;
    case 114:
        valid = detail::ValidateP2193SoftEnumUpdate(body);
        break;
    default:
        return false;
    }
    if (!valid) return false;
    std::string(body).swap(output);
    return true;
}

} // namespace magicstar::packet_adapters
