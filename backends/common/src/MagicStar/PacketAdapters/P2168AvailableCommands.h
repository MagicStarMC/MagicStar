#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_AVAILABLE_COMMANDS_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_AVAILABLE_COMMANDS_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/AvailableCommandsReader.h"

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
  bool unsupported = false;
  const auto status = ReadAvailableCommands(
      body, [&unsupported](std::size_t, std::uint32_t symbol) {
        std::uint32_t target;
        if (!detail::P2168CommandSymbol(symbol, target)) unsupported = true;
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
  // Copy only after full validation. This also supports body aliasing all or
  // part of output, and keeps every failure from changing output.
  std::string candidate(body);
  const auto patch_status = ReadAvailableCommands(
      body, [&candidate](std::size_t offset, std::uint32_t symbol) {
        std::uint32_t target;
        (void)detail::P2168CommandSymbol(symbol, target);
        for (unsigned i = 0; i < 4; ++i) {
          candidate[offset + i] =
              static_cast<char>((target >> (i * 8)) & 0xffU);
        }
      });
  if (patch_status != AvailableCommandsReadStatus::Valid) {
    return AvailableCommandsConversionStatus::InvalidBody;
  }
  output.swap(candidate);
  return AvailableCommandsConversionStatus::Converted;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_AVAILABLE_COMMANDS_H_
