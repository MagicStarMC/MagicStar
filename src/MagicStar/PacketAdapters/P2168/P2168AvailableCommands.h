#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_AVAILABLE_COMMANDS_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_AVAILABLE_COMMANDS_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P975/P975AvailableCommands.h"

namespace magicstar::packet_adapters {

enum class AvailableCommandsConversionStatus {
  Converted,
  InvalidBody,
  UnsupportedParameter,
  CapacityExceeded
};

namespace detail {

[[nodiscard]] inline bool P2168CommandSymbol(std::uint32_t source,
                                             std::uint32_t& target) {
  target = source;
  switch (source & ~0xfffffU) {
    case 0x100000U: {
      const auto type = source & 0xfffffU;
      // LL's public HardNonTerminal values: PoiTag/PoiType were inserted
      // before Command. Values 2 and 3 are distinct and remain unchanged.
      if (type == 87 || type == 88 || type > 94) return false;
      if (type >= 89) target -= 2;
      return true;
    }
    case 0x300000U:
    case 0x1000000U:
    case 0x4100000U:
    case 0x8100000U:
      return true;
    default:
      return false;
  }
}

}  // namespace detail

[[nodiscard]] inline AvailableCommandsConversionStatus
ConvertP2225AvailableCommandsToP2168(std::string_view body,
                                     std::string& output) {
  switch (ConvertLegacyAvailableCommands<detail::P2168CommandSymbol>(body, output)) {
    case P975AvailableCommandsConversionStatus::Converted:
      return AvailableCommandsConversionStatus::Converted;
    case P975AvailableCommandsConversionStatus::CapacityExceeded:
      return AvailableCommandsConversionStatus::CapacityExceeded;
    case P975AvailableCommandsConversionStatus::UnsupportedParameter:
      return AvailableCommandsConversionStatus::UnsupportedParameter;
    case P975AvailableCommandsConversionStatus::InvalidBody:
      return AvailableCommandsConversionStatus::InvalidBody;
  }
  return AvailableCommandsConversionStatus::InvalidBody;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_AVAILABLE_COMMANDS_H_
