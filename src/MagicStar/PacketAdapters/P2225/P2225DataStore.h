#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

namespace magicstar::packet_adapters::detail {

inline constexpr std::size_t kP2225DataStoreNameBytes = 1000;
inline constexpr std::size_t kDataStoreUpdateStringBytes = 5000;

enum class DataStoreScalarKind : std::uint32_t { Number = 0, Boolean = 1, String = 2 };

[[nodiscard]] inline std::optional<DataStoreScalarKind> ReadDataStoreScalar(
    P2225InventoryCursor& cursor, std::size_t max_string_bytes) {
  const auto kind = static_cast<DataStoreScalarKind>(cursor.var32());
  switch (kind) {
    case DataStoreScalarKind::Number: {
      const auto number = cursor.take(8);
      if (!cursor.valid()) return std::nullopt;
      constexpr std::uint32_t kDoubleExponentHighBits = 0x7ff00000U;
      if ((wire::little32(number.substr(4)) & kDoubleExponentHighBits) ==
          kDoubleExponentHighBits) {
        return std::nullopt;
      }
      break;
    }
    case DataStoreScalarKind::Boolean:
      cursor.boolean();
      break;
    case DataStoreScalarKind::String:
      if (cursor.slice().size() > max_string_bytes) return std::nullopt;
      break;
    default:
      return std::nullopt;
  }
  if (!cursor.valid()) return std::nullopt;
  return kind;
}

[[nodiscard]] inline std::optional<std::uint32_t> ReadDataStoreCount(
    P2225InventoryCursor& cursor) {
  const auto bytes = cursor.take(4);
  if (!cursor.valid()) return std::nullopt;
  const auto count = wire::little32(bytes);
  if (count == std::numeric_limits<std::uint32_t>::max()) return std::nullopt;
  return count;
}

struct P2225DataStoreUpdateView {
  std::string_view store;
  std::string_view property;
  std::string_view path;
  DataStoreScalarKind kind;
  std::uint32_t property_count;
  std::uint32_t path_count;
};

[[nodiscard]] inline std::optional<P2225DataStoreUpdateView> ReadP2225DataStoreUpdate(
    P2225InventoryCursor& cursor) {
  const auto store = cursor.slice();
  const auto property = cursor.slice();
  const auto path = cursor.slice();
  if (store.empty() || store.size() > kP2225DataStoreNameBytes ||
      property.empty() || property.size() > kP2225DataStoreNameBytes ||
      path.size() > kP2225DataStoreNameBytes) {
    return std::nullopt;
  }
  const auto kind = ReadDataStoreScalar(cursor, kDataStoreUpdateStringBytes);
  const auto property_count = ReadDataStoreCount(cursor);
  const auto path_count = ReadDataStoreCount(cursor);
  if (!kind || !property_count || !path_count) return std::nullopt;
  return P2225DataStoreUpdateView{store, property, path, *kind, *property_count, *path_count};
}

}  // namespace magicstar::packet_adapters::detail
