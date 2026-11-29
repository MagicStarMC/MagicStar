#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

namespace magicstar::packet_adapters {
namespace detail {

inline constexpr std::size_t kDiagnosticsTimingBytes = 9 * 4;
inline constexpr std::size_t kDiagnosticsEntityTimingBytes = 8 + 1;
inline constexpr std::size_t kDiagnosticsSystemTimingBytes = 17;
inline constexpr std::size_t kDiagnosticsSystemCategoryBytes = 8;

inline void ReadDiagnosticsEntityTimingPrefix(P2225InventoryCursor& cursor) {
  cursor.slice();
  cursor.slice();
  cursor.take(kDiagnosticsEntityTimingBytes);
}

[[nodiscard]] inline bool ReadDiagnosticsNamedRecords(P2225InventoryCursor& cursor,
                                                       std::size_t value_bytes) {
  const auto count = cursor.var32();
  if (!cursor.countFits(count, 1 + value_bytes)) return false;
  for (std::uint32_t i = 0; i < count && cursor.valid(); ++i) {
    cursor.slice();
    cursor.take(value_bytes);
  }
  return cursor.valid();
}

[[nodiscard]] inline std::optional<std::uint32_t> ReadDiagnosticsWhiskerScopes(
    P2225InventoryCursor& cursor) {
  const auto count = cursor.var32();
  if (!cursor.countFits(count, 26)) return std::nullopt;
  for (std::uint32_t i = 0; i < count && cursor.valid(); ++i) {
    cursor.slice();
    cursor.slice();
    cursor.take(24);
  }
  if (!cursor.valid()) return std::nullopt;
  return count;
}

}  // namespace detail

struct P2225DiagnosticsCounts {
  std::uint32_t memory_categories;
  std::uint32_t whisker_scopes;
};

[[nodiscard]] inline std::optional<P2225DiagnosticsCounts> ReadP2225DiagnosticsCounts(
    std::string_view body) {
  using namespace detail;
  P2225InventoryCursor cursor(body);
  cursor.take(kDiagnosticsTimingBytes);
  const auto memory_count = cursor.var32();
  constexpr std::uint8_t kExecutable = 110;
  if (!cursor.countFits(memory_count, 9)) return std::nullopt;
  for (std::uint32_t i = 0; i < memory_count; ++i) {
    if (cursor.byte() > kExecutable) return std::nullopt;
    cursor.take(8);
  }

  const auto entity_count = cursor.var32();
  if (!cursor.countFits(entity_count, 13)) return std::nullopt;
  for (std::uint32_t i = 0; i < entity_count && cursor.valid(); ++i) {
    ReadDiagnosticsEntityTimingPrefix(cursor);
    if (cursor.boolean()) cursor.take(12);
    if (cursor.boolean()) cursor.slice();
  }

  if (!ReadDiagnosticsNamedRecords(cursor, kDiagnosticsSystemTimingBytes))
    return std::nullopt;
  if (cursor.boolean() && !ReadDiagnosticsNamedRecords(cursor, kDiagnosticsSystemCategoryBytes))
    return std::nullopt;
  const auto scope_count = ReadDiagnosticsWhiskerScopes(cursor);
  if (!scope_count || !cursor.finished()) return std::nullopt;
  return P2225DiagnosticsCounts{memory_count, *scope_count};
}

}  // namespace magicstar::packet_adapters
