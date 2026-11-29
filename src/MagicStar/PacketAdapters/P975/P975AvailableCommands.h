#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include "MagicStar/PacketAdapters/Common/AvailableCommandsReader.h"

namespace magicstar::packet_adapters {
enum class P975AvailableCommandsConversionStatus {
  Converted, InvalidBody, UnsupportedParameter, CapacityExceeded
};
namespace detail {
[[nodiscard]] inline bool P975CommandSymbol(std::uint32_t source, std::uint32_t& target) {
  target = source;
  switch (source & ~0xfffffU) {
    case 0x100000U: {
      const auto type = source & 0xfffffU;
      // CB975 7163a6a: Command=87 through CodeBuilderSelector=92.
      // Native 2225 inserts PoiTag/PoiType at 87/88. ID 2 is unused.
      if (type == 2 || type == 87 || type == 88 || type > 94) return false;
      if (type >= 89) target -= 2;
      return true;
    }
    case 0x300000U: case 0x1000000U: case 0x4100000U: case 0x8100000U:
      return true;
    default: return false;
  }
}
inline void P975CommandCount(std::string& bytes, std::uint32_t count) {
  do {
    const auto next = count >> 7;
    bytes.push_back(static_cast<char>((count & 127) | (next ? 128 : 0)));
    count = next;
  } while (count);
}
}  // namespace detail

template <auto ProjectSymbol>
[[nodiscard]] inline P975AvailableCommandsConversionStatus ConvertLegacyAvailableCommands(
    std::string_view body, std::string& output) {
  using Status = P975AvailableCommandsConversionStatus;
  const auto validation = ReadAvailableCommands(body, [](std::size_t, std::uint32_t) {});
  if (validation == AvailableCommandsReadStatus::CapacityExceeded) return Status::CapacityExceeded;
  if (validation != AvailableCommandsReadStatus::Valid) return Status::InvalidBody;
  detail::StartGameCursor cursor(body);
  const auto strings = [&] {
    const auto count = cursor.var32();
    for (std::uint32_t i = 0; i < count; ++i) cursor.string();
  };
  strings(); strings(); strings();
  const auto enums = cursor.var32();
  for (std::uint32_t i = 0; i < enums; ++i) { cursor.string(); cursor.skip(static_cast<std::size_t>(cursor.var32()) * 4); }
  const auto chains = cursor.var32();
  for (std::uint32_t i = 0; i < chains; ++i) {
    cursor.string(); const auto values = cursor.var32();
    for (std::uint32_t j = 0; j < values; ++j) { (void)cursor.var32(); (void)cursor.var32(); }
  }
  const auto command_count_offset = cursor.offset();
  const auto commands = cursor.var32();
  std::string retained_commands;
  std::uint32_t retained_count = 0;
  for (std::uint32_t i = 0; i < commands; ++i) {
    const auto command_start = cursor.offset();
    cursor.string(); cursor.string(); cursor.skip(2); cursor.string(); cursor.skip(4);
    cursor.skip(static_cast<std::size_t>(cursor.var32()) * 4);
    const auto overload_count_offset = cursor.offset();
    const auto overloads = cursor.var32();
    std::string retained_overloads;
    std::uint32_t retained = 0;
    for (std::uint32_t j = 0; j < overloads; ++j) {
      const auto start = cursor.offset();
      (void)cursor.boolean();
      const auto parameters = cursor.var32();
      bool supported = true;
      std::string overload;
      std::size_t copied = start;
      for (std::uint32_t k = 0; k < parameters; ++k) {
        cursor.string();
        const auto symbol_offset = cursor.offset();
        const auto source = cursor.little32();
        std::uint32_t target = source;
        supported &= ProjectSymbol(source, target);
        overload.append(body.substr(copied, symbol_offset - copied));
        for (unsigned b = 0; b < 4; ++b) overload.push_back(static_cast<char>(target >> (8 * b)));
        copied = cursor.offset();
        (void)cursor.boolean(); (void)cursor.byte();
      }
      overload.append(body.substr(copied, cursor.offset() - copied));
      if (supported) { retained_overloads += overload; ++retained; }
    }
    // Enum tables are retained verbatim, so surviving aliases, constraints,
    // chained subcommands and parameters keep their original stable indices.
    if (retained || !overloads) {
      retained_commands.append(body.substr(command_start, overload_count_offset - command_start));
      detail::P975CommandCount(retained_commands, retained);
      retained_commands += retained_overloads;
      ++retained_count;
    }
  }
  std::string candidate(body.substr(0, command_count_offset));
  detail::P975CommandCount(candidate, retained_count);
  candidate += retained_commands;
  candidate.append(body.substr(cursor.offset()));
  if (candidate.size() > kAvailableCommandsBodyBudget) return Status::CapacityExceeded;
  output.swap(candidate);
  return Status::Converted;
}

[[nodiscard]] inline P975AvailableCommandsConversionStatus ConvertP2225AvailableCommandsToP975(
    std::string_view body, std::string& output) {
  return ConvertLegacyAvailableCommands<detail::P975CommandSymbol>(body, output);
}
}  // namespace magicstar::packet_adapters
