#pragma once

#include <cstdint>
#include <optional>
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

enum class CommandLayout { Chained, Pre594 };

template <auto ProjectSymbol, auto ProjectPermission = nullptr, CommandLayout Layout = CommandLayout::Chained>
[[nodiscard]] inline P975AvailableCommandsConversionStatus ConvertLegacyAvailableCommands(
    std::string_view body, std::string& output) {
  using Status = P975AvailableCommandsConversionStatus;
  constexpr bool classic = Layout == CommandLayout::Pre594;
  static_assert(!classic || ProjectPermission != nullptr);
  const auto validation = ReadAvailableCommands(body, [](std::size_t, std::uint32_t) {});
  if (validation == AvailableCommandsReadStatus::CapacityExceeded) return Status::CapacityExceeded;
  if (validation != AvailableCommandsReadStatus::Valid) return Status::InvalidBody;
  detail::StartGameCursor cursor(body);
  const auto appendLittle = [](std::string& out, std::uint32_t value, unsigned width) {
    for (unsigned i = 0; i < width; ++i) out.push_back(static_cast<char>(value >> (8 * i)));
  };
  const auto strings = [&] {
    const auto count = cursor.var32();
    for (std::uint32_t i = 0; i < count; ++i) cursor.string();
    return count;
  };
  const auto enum_values = strings();
  const auto chain_values_start = cursor.offset();
  strings();
  const auto suffix_start = cursor.offset();
  strings();
  std::string legacy_tables;
  if constexpr (classic) {
    legacy_tables.append(body.substr(0, chain_values_start));
    legacy_tables.append(body.substr(suffix_start, cursor.offset() - suffix_start));
  } else if constexpr (ProjectPermission != nullptr) legacy_tables.append(body.substr(0, cursor.offset()));
  const auto enums = cursor.var32();
  if constexpr (ProjectPermission != nullptr) detail::P975CommandCount(legacy_tables, enums);
  for (std::uint32_t i = 0; i < enums; ++i) {
    const auto start = cursor.offset();
    cursor.string();
    const auto count = cursor.var32();
    if constexpr (ProjectPermission != nullptr) {
      legacy_tables.append(body.substr(start, cursor.offset() - start));
      const unsigned indexWidth = enum_values <= 0xff ? 1 : enum_values <= 0xffff ? 2 : 4;
      for (std::uint32_t j = 0; j < count; ++j) appendLittle(legacy_tables, cursor.little32(), indexWidth);
    } else {
      cursor.skip(static_cast<std::size_t>(count) * 4);
    }
  }
  const auto chains = cursor.var32();
  if constexpr (ProjectPermission != nullptr && !classic) detail::P975CommandCount(legacy_tables, chains);
  for (std::uint32_t i = 0; i < chains; ++i) {
    const auto start = cursor.offset();
    cursor.string();
    const auto values = cursor.var32();
    if constexpr (ProjectPermission != nullptr && !classic)
      legacy_tables.append(body.substr(start, cursor.offset() - start));
    for (std::uint32_t j = 0; j < values; ++j) {
      const auto index = cursor.var32();
      const auto type = cursor.var32();
      if constexpr (ProjectPermission != nullptr && !classic) {
        if (index > 0xffff || type > 0xffff) return Status::UnsupportedParameter;
        appendLittle(legacy_tables, index, 2);
        appendLittle(legacy_tables, type, 2);
      }
    }
  }
  const auto command_count_offset = cursor.offset();
  const auto commands = cursor.var32();
  std::string retained_commands;
  std::uint32_t retained_count = 0;
  for (std::uint32_t i = 0; i < commands; ++i) {
    const auto command_start = cursor.offset();
    const auto commandName = cursor.readString();
    cursor.string(); cursor.skip(2);
    const auto permission_offset = cursor.offset();
    const auto permission = cursor.readString();
    const auto after_permission = cursor.offset();
    cursor.skip(4);
    const auto chain_count = cursor.var32();
    const auto chain_offsets = cursor.offset();
    cursor.skip(static_cast<std::size_t>(chain_count) * 4);
    const auto overload_count_offset = cursor.offset();
    const auto overloads = cursor.var32();
    std::string retained_overloads;
    std::uint32_t retained = 0;
    for (std::uint32_t j = 0; j < overloads; ++j) {
      const auto start = cursor.offset();
      const auto chained = cursor.boolean();
      const auto after_chaining = cursor.offset();
      const auto parameters = cursor.var32();
      // The terminal "execute run <command>" overload needs no chain table.
      // Nonterminal alternatives still reference 0x81 and must be omitted.
      bool supported = !classic || !chained || (commandName == "execute" && parameters == 2);
      std::string overload;
      std::size_t copied = classic ? after_chaining : start;
      for (std::uint32_t k = 0; k < parameters; ++k) {
        const auto parameterName = cursor.readString();
        const auto symbol_offset = cursor.offset();
        const auto source = cursor.little32();
        std::uint32_t target = source;
        supported &= ProjectSymbol(source, target);
        if constexpr (classic) supported &= (source >> 20) != 0x81U;
        if constexpr (classic) {
          if (chained) supported &= k == 0 ? (source >> 20) == 3 && parameterName == "subcommand"
                                          : parameterName == "command" && (target == 0x10004a || target == 0x10004b);
        }
        overload.append(body.substr(copied, symbol_offset - copied));
        for (unsigned b = 0; b < 4; ++b) overload.push_back(static_cast<char>(target >> (8 * b)));
        copied = cursor.offset();
        (void)cursor.boolean(); (void)cursor.byte();
      }
      overload.append(body.substr(copied, cursor.offset() - copied));
      if (supported) { retained_overloads += overload; ++retained; }
    }
    // Keep each retained table's order so aliases and constraints stay valid.
    std::optional<char> legacy_permission;
    if constexpr (ProjectPermission != nullptr) legacy_permission = ProjectPermission(permission);
    if ((retained || !overloads) && (ProjectPermission == nullptr || legacy_permission)) {
      if constexpr (ProjectPermission == nullptr) {
        retained_commands.append(body.substr(command_start, overload_count_offset - command_start));
      } else {
        retained_commands.append(body.substr(command_start, permission_offset - command_start));
        retained_commands.push_back(*legacy_permission);
        if constexpr (classic) {
          retained_commands.append(body.substr(after_permission, 4)); // alias only
        } else {
          retained_commands.append(body.substr(after_permission, chain_offsets - after_permission));
          detail::StartGameCursor offsets(body.substr(chain_offsets, overload_count_offset - chain_offsets));
          for (std::uint32_t j = 0; j < chain_count; ++j) {
            const auto offset = offsets.little32();
            if (offset > 0xffff) return Status::UnsupportedParameter;
            appendLittle(retained_commands, offset, 2);
          }
        }
      }
      detail::P975CommandCount(retained_commands, retained);
      retained_commands += retained_overloads;
      ++retained_count;
    }
  }
  std::string candidate = ProjectPermission == nullptr ? std::string(body.substr(0, command_count_offset)) :
                                                         std::move(legacy_tables);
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
