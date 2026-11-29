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
} // namespace detail

[[nodiscard]] inline P975AvailableCommandsConversionStatus ConvertP2225AvailableCommandsToP944(
    std::string_view body, std::string& output) {
    return ConvertLegacyAvailableCommands<detail::ProjectP944CommandSymbol>(body, output);
}
} // namespace magicstar::packet_adapters
