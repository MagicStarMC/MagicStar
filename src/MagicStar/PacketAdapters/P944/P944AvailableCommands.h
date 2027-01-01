#pragma once

#include "MagicStar/PacketAdapters/P975/P975AvailableCommands.h"

namespace magicstar::packet_adapters {
namespace detail {
inline bool ProjectP944CommandSymbol(std::uint32_t source, std::uint32_t& target) {
    if (!P975CommandSymbol(source, target)) return false;
    if ((target & ~0xfffffU) != 0x100000U) return true;
    // The effective 944 Cloudburst serializer has no RValue or clock-marker
    // parameter. Command through CodeBuilderSelector shift down one slot.
    const auto type = target & 0xfffffU;
    if (type == 4 || type == 86) return false;
    if (type >= 87) --target;
    return true;
}

inline constexpr std::string_view commandPermissions[] = {"any", "gamedirectors", "admin", "host", "owner", "internal"};
inline std::optional<char> ProjectP121CommandPermission(std::string_view permission) {
    for (unsigned i = 0; i < std::size(commandPermissions); ++i)
        if (commandPermissions[i] == permission) return static_cast<char>(i);
    return std::nullopt;
}
} // namespace detail

[[nodiscard]] inline P975AvailableCommandsConversionStatus ConvertP2225AvailableCommandsToP944(
    std::string_view body, std::string& output) {
    return ConvertLegacyAvailableCommands<detail::ProjectP944CommandSymbol>(body, output);
}

[[nodiscard]] inline P975AvailableCommandsConversionStatus ConvertP2225AvailableCommandsToP121(
    int protocol, std::string_view body, std::string& output) {
    return protocol == 898 ? ConvertP2225AvailableCommandsToP944(body, output) :
        ConvertLegacyAvailableCommands<detail::ProjectP944CommandSymbol, detail::ProjectP121CommandPermission>(body, output);
}
} // namespace magicstar::packet_adapters
