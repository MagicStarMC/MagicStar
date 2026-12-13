#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_AVAILABLE_COMMANDS_TO_P2225_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_AVAILABLE_COMMANDS_TO_P2225_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2168AvailableCommands.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline AvailableCommandsConversionStatus
ConvertP2168AvailableCommandsToP2225(std::string_view body,
                                     std::string& output) {
  std::optional<std::string> projected;
  bool unsupported = false;
  const auto status = ReadAvailableCommands(
      body, [&](std::size_t offset, std::uint32_t symbol) {
        switch (symbol & ~0xfffffU) {
          case 0x100000U: {
            const auto type = symbol & 0xfffffU;
            // The pinned HardNonTerminal names and IDs match through
            // ClockTimeMarkerName (86). PoiTag and PoiType shift Command,
            // SlashCommand and the four CodeBuilder symbols from 87–92 to
            // 89–94. Only the first byte of the LE32 value changes.
            if (type <= 86) break;
            if (type > 92) {
              unsupported = true;
              break;
            }
            if (!projected) projected.emplace(body);
            (*projected)[offset] = static_cast<char>(type + 2);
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
  if (status == AvailableCommandsReadStatus::CapacityExceeded) {
    return AvailableCommandsConversionStatus::CapacityExceeded;
  }
  if (status != AvailableCommandsReadStatus::Valid) {
    return AvailableCommandsConversionStatus::InvalidBody;
  }
  if (unsupported) {
    return AvailableCommandsConversionStatus::UnsupportedParameter;
  }
  if (!projected) projected.emplace(body);
  output.swap(*projected);
  return AvailableCommandsConversionStatus::Converted;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_AVAILABLE_COMMANDS_TO_P2225_H_
