#pragma once

#include "MagicStar/PacketAdapters/AvailableCommandsReader.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters {

enum class P1001AvailableCommandsStatus { Converted, Malformed, Unsupported, TooLarge };

[[nodiscard]] inline P1001AvailableCommandsStatus ConvertP1001AvailableCommandsToP2225(
    std::string_view body, std::string& output) {
    using Status = P1001AvailableCommandsStatus;
    constexpr std::uint32_t indexMask = 0xfffffU;
    std::optional<std::string> projected;
    bool unsupported = false;
    const auto readStatus = ReadAvailableCommands(body, [&](std::size_t offset, std::uint32_t symbol) {
        switch (symbol & ~indexMask) {
        case 0x100000U: {
            const auto type = symbol & indexMask;
            if (type > 92) {
                unsupported = true;
            } else if (type >= 87) {
                // PoiTag and PoiType enter the hard-symbol table ahead of
                // Command. The shifted identifiers still fit in the low byte.
                if (!projected) projected.emplace(body);
                (*projected)[offset] = static_cast<char>(type + 2);
            }
            break;
        }
        case 0x300000U:  // Fixed enum.
        case 0x1000000U: // Suffix.
        case 0x4100000U: // Dynamic enum.
        case 0x8100000U: // Chained command.
            break;
        default:
            unsupported = true;
        }
    });
    if (readStatus == AvailableCommandsReadStatus::CapacityExceeded) return Status::TooLarge;
    if (readStatus != AvailableCommandsReadStatus::Valid) return Status::Malformed;
    if (unsupported) return Status::Unsupported;

    // Keep the source view valid until the output can be committed, including
    // when the view refers to only part of output.
    if (!projected) projected.emplace(body);
    output.swap(*projected);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
