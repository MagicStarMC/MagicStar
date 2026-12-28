#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_ACTOR_DATA_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_ACTOR_DATA_H_
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"
namespace magicstar::packet_adapters {
enum class P2225ActorDataConversionStatus {
  Converted,
  Malformed,
  Unsupported,
  TooLarge,
  Omitted
};
inline constexpr std::size_t kP2225ActorDataBodyBudget = 8U * 1024U * 1024U;
namespace detail {
enum class ActorMetadataSelector { LegacyTypeOnly, TypeAndSelector };

struct P2225ActorMetadataEntry {
  std::uint32_t key = 0;
  std::uint32_t type = 0;
  std::int32_t integer = 0;
  std::size_t begin = 0;
  std::size_t selector_offset = 0;
  std::size_t value_offset = 0;
  std::size_t end = 0;
};
inline P2225ActorDataConversionStatus ReadP2225ActorMetadataHeader(
    StartGameCursor& cursor, P2225ActorMetadataEntry& entry,
    ActorMetadataSelector format = ActorMetadataSelector::TypeAndSelector) {
  entry.begin = cursor.offset();
  entry.key = cursor.var32();
  entry.type = cursor.var32();
  entry.selector_offset = cursor.offset();
  auto selector = format == ActorMetadataSelector::TypeAndSelector ? cursor.byte() : entry.type;
  entry.value_offset = cursor.offset();
  if (!cursor.valid() || entry.type != selector)
    return P2225ActorDataConversionStatus::Malformed;
  if (entry.type > 8) return P2225ActorDataConversionStatus::Unsupported;
  return P2225ActorDataConversionStatus::Converted;
}
inline void ReadP2225ActorMetadataValue(StartGameCursor& cursor,
                                        P2225ActorMetadataEntry& entry) {
  switch (entry.type) {
    case 0:
      cursor.skip(1);
      break;
    case 1:
      cursor.skip(2);
      break;
    case 2:
      entry.integer = cursor.signed32();
      break;
    case 3:
      cursor.finiteFloat();
      break;
    case 4:
      cursor.string();
      break;
    case 5:
      ReadLegacyNetworkNbtCompound(cursor);
      break;
    case 6:
      cursor.vars(3);
      break;
    case 7:
      cursor.var64();
      break;
    case 8:
      for (unsigned axis = 0; axis < 3; ++axis) cursor.finiteFloat();
      break;
  }
  entry.end = cursor.offset();
}
inline P2225ActorDataConversionStatus ReadP2225ActorMetadata(
    StartGameCursor& cursor, std::vector<P2225ActorMetadataEntry>& entries,
    ActorMetadataSelector format = ActorMetadataSelector::TypeAndSelector) {
  auto count = cursor.count(cursor.var32(), format == ActorMetadataSelector::TypeAndSelector ? 4 : 3);
  for (std::uint32_t index = 0; index < count && cursor.valid(); ++index) {
    P2225ActorMetadataEntry entry;
    auto status = ReadP2225ActorMetadataHeader(cursor, entry, format);
    if (status != P2225ActorDataConversionStatus::Converted) return status;
    ReadP2225ActorMetadataValue(cursor, entry);
    entries.push_back(entry);
  }
  return cursor.valid() ? P2225ActorDataConversionStatus::Converted
                        : P2225ActorDataConversionStatus::Malformed;
}
inline void ReadP2225ActorProperties(StartGameCursor& cursor) {
  auto integers = cursor.count(cursor.var32(), 2);
  for (std::uint32_t index = 0; index < integers && cursor.valid(); ++index)
    cursor.vars(2);
  auto floats = cursor.count(cursor.var32(), 5);
  for (std::uint32_t index = 0; index < floats && cursor.valid(); ++index) {
    (void)cursor.var32();
    cursor.finiteFloat();
  }
}
}  // namespace detail
}  // namespace magicstar::packet_adapters
#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_ACTOR_DATA_H_
