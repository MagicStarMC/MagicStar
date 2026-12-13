#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/AvailableCommandsReader.h"
#include "MagicStar/PacketAdapters/P2168PlayerChat.h"
#include "MagicStar/PacketAdapters/P2168PlayerRequests.h"
#include "MagicStar/PacketAdapters/P2225CommandEditors.h"
#include "MagicStar/PacketAdapters/P2225TextReader.h"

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

[[nodiscard]] inline bool IsP2193CommandSymbol(std::uint32_t symbol) {
    switch (symbol & ~0xfffffU) {
    case 0x100000U: {
        const auto type = symbol & 0xfffffU;
        // Native 26.51 and 26.60 both use 90 for the /execute slash command
        // parameter. The older 26.40 catalog uses 88 for that parameter.
        return type <= 86 || type == 90;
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

[[nodiscard]] inline bool ValidateP2193CommandCatalog(std::string_view body) {
    bool supported = true;
    const auto status = ReadAvailableCommands(body, [&supported](std::size_t, std::uint32_t symbol) {
        supported &= IsP2193CommandSymbol(symbol);
    });
    return supported && status == AvailableCommandsReadStatus::Valid;
}

[[nodiscard]] inline bool ValidateP2193CommandOutput(std::string_view body) {
    PacketCursor cursor(body);
    if (cursor.readString() != "player") return false;
    return ReadCommandOutputAfterOrigin(cursor, [](PacketCursor&) {}).has_value();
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
        valid = detail::ValidateP2193CommandCatalog(body);
        break;
    case 79:
        valid = detail::ValidateP2193CommandOutput(body);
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
