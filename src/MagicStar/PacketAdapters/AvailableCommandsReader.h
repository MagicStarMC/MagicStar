#ifndef MAGICSTAR_PACKET_ADAPTERS_AVAILABLE_COMMANDS_READER_H_
#define MAGICSTAR_PACKET_ADAPTERS_AVAILABLE_COMMANDS_READER_H_

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>

#include "MagicStar/PacketAdapters/P1001StartGameAdapter.h"

namespace magicstar::packet_adapters {

enum class AvailableCommandsReadStatus { Valid, InvalidBody, CapacityExceeded };

// A local allocation/work budget, not a protocol limit.
inline constexpr std::size_t kAvailableCommandsBodyBudget = 8U * 1024U * 1024U;

// The pinned p2168 and p2225 packets share this wire grammar. The visitor sees
// parameter type offsets and symbols only; callers must commit after Valid.
template <typename Visitor>
[[nodiscard]] AvailableCommandsReadStatus ReadAvailableCommands(
    std::string_view body, Visitor&& visitor) {
  if (body.size() > kAvailableCommandsBodyBudget) {
    return AvailableCommandsReadStatus::CapacityExceeded;
  }
  detail::StartGameCursor cursor(body);
  const auto read_strings = [&cursor]() {
    const auto count = cursor.count(cursor.var32(), 1);
    for (std::uint32_t i = 0; i < count && cursor.valid(); ++i) {
      cursor.string();
    }
    return count;
  };
  const auto enum_values = read_strings();
  const auto chained_values = read_strings();
  const auto suffixes = read_strings();
  const auto fixed_enums = cursor.count(cursor.var32(), 2);
  for (std::uint32_t i = 0; i < fixed_enums && cursor.valid(); ++i) {
    cursor.string();
    const auto count = cursor.count(cursor.var32(), 4);
    for (std::uint32_t j = 0; j < count && cursor.valid(); ++j) {
      if (cursor.little32() >= enum_values) {
        return AvailableCommandsReadStatus::InvalidBody;
      }
    }
  }
  const auto chained_defs = cursor.count(cursor.var32(), 2);
  for (std::uint32_t i = 0; i < chained_defs && cursor.valid(); ++i) {
    cursor.string();
    const auto count = cursor.count(cursor.var32(), 2);
    for (std::uint32_t j = 0; j < count && cursor.valid(); ++j) {
      const auto first = cursor.var32();
      const auto second = cursor.var32();
      if (first >= chained_values || second >= chained_values) {
        return AvailableCommandsReadStatus::InvalidBody;
      }
    }
  }
  bool has_soft_enum = false;
  std::uint32_t max_soft_enum = 0;
  const auto commands = cursor.count(cursor.var32(), 11);
  for (std::uint32_t i = 0; i < commands && cursor.valid(); ++i) {
    cursor.string();
    cursor.string();
    cursor.skip(2);
    cursor.string();
    const auto alias = cursor.little32();
    if (alias != std::numeric_limits<std::uint32_t>::max() &&
        alias >= fixed_enums) {
      return AvailableCommandsReadStatus::InvalidBody;
    }
    const auto chains = cursor.count(cursor.var32(), 4);
    for (std::uint32_t j = 0; j < chains && cursor.valid(); ++j) {
      if (cursor.little32() >= chained_defs) {
        return AvailableCommandsReadStatus::InvalidBody;
      }
    }
    const auto overloads = cursor.count(cursor.var32(), 2);
    for (std::uint32_t j = 0; j < overloads && cursor.valid(); ++j) {
      (void)cursor.boolean();
      const auto parameters = cursor.count(cursor.var32(), 7);
      for (std::uint32_t k = 0; k < parameters && cursor.valid(); ++k) {
        cursor.string();
        const auto offset = cursor.offset();
        const auto symbol = cursor.little32();
        (void)cursor.boolean();
        (void)cursor.byte();
        if (!cursor.valid()) break;
        const auto flags = symbol & ~0xfffffU;
        const auto index = symbol & 0xfffffU;
        if ((flags == 0x300000U && index >= fixed_enums) ||
            (flags == 0x1000000U && index >= suffixes) ||
            (flags == 0x8100000U && index >= chained_defs)) {
          return AvailableCommandsReadStatus::InvalidBody;
        }
        if (flags == 0x4100000U) {
          has_soft_enum = true;
          if (index > max_soft_enum) max_soft_enum = index;
        }
        visitor(offset, symbol);
      }
    }
  }
  const auto dynamic_enums = cursor.count(cursor.var32(), 2);
  for (std::uint32_t i = 0; i < dynamic_enums && cursor.valid(); ++i) {
    cursor.string();
    (void)read_strings();
  }
  if (has_soft_enum && max_soft_enum >= dynamic_enums) {
    return AvailableCommandsReadStatus::InvalidBody;
  }
  const auto constraints = cursor.count(cursor.var32(), 9);
  for (std::uint32_t i = 0; i < constraints && cursor.valid(); ++i) {
    const auto value = cursor.little32();
    const auto enumeration = cursor.little32();
    if (value >= enum_values || enumeration >= fixed_enums) {
      return AvailableCommandsReadStatus::InvalidBody;
    }
    cursor.skip(cursor.var32());
  }
  return cursor.finished() ? AvailableCommandsReadStatus::Valid
                           : AvailableCommandsReadStatus::InvalidBody;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_AVAILABLE_COMMANDS_READER_H_
