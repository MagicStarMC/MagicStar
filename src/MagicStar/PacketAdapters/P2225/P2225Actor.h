#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_ACTOR_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_ACTOR_H_
#include <bit>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P2225/P2225ActorDataCodec.h"
#include "MagicStar/PacketAdapters/P2225/P2225Item.h"
namespace magicstar::packet_adapters {

struct P2225MinecartDisplayActor {
  std::uint64_t runtime_id;
  std::string_view actor_type;
};

[[nodiscard]] inline constexpr std::string_view CanonicalP2225DisplayMinecartType(std::string_view type) {
  constexpr std::string_view allowed[] = {
      "minecraft:minecart", "minecraft:chest_minecart", "minecraft:hopper_minecart",
      "minecraft:tnt_minecart", "minecraft:command_block_minecart",
  };
  for (auto candidate : allowed) {
    if (candidate == type) return candidate;
  }
  return {};
}

namespace detail {
inline void ReadP2225ActorLinks(StartGameCursor& cursor) {
  auto links = cursor.count(cursor.var32(), 9);
  for (std::uint32_t index = 0; index < links && cursor.valid(); ++index) {
    cursor.var64();
    cursor.var64();
    (void)cursor.byte();
    cursor.booleans(2);
    cursor.finiteFloat();
  }
}
inline bool ReadP2225PassengerOfBlock(StartGameCursor& cursor) {
  auto present = cursor.boolean();
  if (present) {
    cursor.vars(3);
    for (unsigned index = 0; index < 5; ++index) cursor.finiteFloat();
    if (cursor.byte() > 2) cursor.invalidate();
  }
  return present;
}
inline void ReadP2225AbilityData(StartGameCursor& cursor) {
  cursor.skip(10);  // Fixed int64 unique ID and two byte permissions.
  auto layers = cursor.count(cursor.var32(), 22);
  for (std::uint32_t index = 0; index < layers && cursor.valid(); ++index) {
    cursor.skip(10);
    for (unsigned scalar = 0; scalar < 3; ++scalar) cursor.finiteFloat();
  }
}
struct P2225ActorEnvelope {
  std::string_view actor_type;
  std::size_t item_offset = 0;
  std::size_t item_end = 0;
  P2225ItemInstanceNewView item;
  std::size_t metadata_offset = 0;
  std::size_t metadata_end = 0;
  std::vector<P2225ActorMetadataEntry> metadata;
  std::size_t passenger_offset = 0;
  std::size_t passenger_end = 0;
  bool passenger_present = false;

  // Only AddPlayer has both an item and a block passenger optional. A dropped
  // item cannot fall back to air without losing the entity's actual identity.
  [[nodiscard]] bool hasPlayerEquipment() const { return item_end && passenger_end; }
};

enum class ActorMetadataSelector { LegacyTypeOnly, TypeAndSelector };

template <auto ProjectBlock>
[[nodiscard]] inline std::optional<std::string> ProjectClassicActorMetadata(
    std::string_view body, const std::vector<P2225ActorMetadataEntry>& metadata,
    std::string_view actorType, ActorMetadataSelector selector) {
  std::string entries;
  std::uint32_t retained = 0;
  for (const auto& field : metadata) {
    if (field.key > 143) continue;
    const bool displayTile = field.key == 16 && field.type == 2 && field.integer != 0;
    if (displayTile && CanonicalP2225DisplayMinecartType(actorType).empty()) continue;
    const auto headerEnd = selector == ActorMetadataSelector::TypeAndSelector
        ? field.value_offset : field.selector_offset;
    if (displayTile || (field.key == 23 && field.type == 2 && field.integer != 0)) {
      const auto mapped = ProjectBlock(std::bit_cast<std::uint32_t>(field.integer));
      if (!mapped) continue;
      entries.append(body.substr(field.begin, headerEnd - field.begin));
      wire::appendVarUInt32(entries, (*mapped << 1) ^ (0U - (*mapped >> 31)));
    } else {
      entries.append(body.substr(field.begin, headerEnd - field.begin));
      entries.append(body.substr(field.value_offset, field.end - field.value_offset));
    }
    if (entries.size() > kP2225ActorDataBodyBudget - 5) return std::nullopt;
    ++retained;
  }
  std::string projected;
  wire::appendVarUInt32(projected, retained);
  projected.append(entries);
  return projected;
}

inline bool ReadP2225ActorItem(std::string_view body, StartGameCursor& cursor,
                               P2225ActorEnvelope& view) {
  view.item_offset = cursor.offset();
  P2225InventoryCursor item_cursor(body.substr(cursor.offset()));
  if (!ReadP2225ItemInstanceNew(item_cursor, view.item)) return false;
  cursor.skip(item_cursor.offset());
  view.item_end = cursor.offset();
  return cursor.valid();
}
inline P2225ActorDataConversionStatus ReadP2225ActorEnvelopeMetadata(
    StartGameCursor& cursor, P2225ActorEnvelope& view) {
  view.metadata_offset = cursor.offset();
  auto status = ReadP2225ActorMetadata(cursor, view.metadata);
  view.metadata_end = cursor.offset();
  return status;
}
inline std::pair<std::size_t, std::size_t> ReadP2225AddActorPrefix(StartGameCursor& cursor) {
  cursor.var64();
  cursor.var64();
  const auto type_length = cursor.var32();
  const auto type_offset = cursor.offset();
  cursor.skip(type_length);
  for (unsigned scalar = 0; scalar < 10; ++scalar) cursor.finiteFloat();
  auto attributes = cursor.count(cursor.var32(), 13);
  for (std::uint32_t index = 0; index < attributes && cursor.valid(); ++index) {
    cursor.string();
    for (unsigned scalar = 0; scalar < 3; ++scalar) cursor.finiteFloat();
  }
  return {type_offset, type_length};
}
template <typename ReadPassenger>
inline P2225ActorDataConversionStatus ReadAddActorEnvelope(
    std::string_view body, P2225ActorEnvelope& view, ReadPassenger read_passenger) {
  StartGameCursor cursor(body);
  const auto [type_offset, type_length] = ReadP2225AddActorPrefix(cursor);
  if (!cursor.valid()) return P2225ActorDataConversionStatus::Malformed;
  view.actor_type = body.substr(type_offset, type_length);
  auto status = ReadP2225ActorEnvelopeMetadata(cursor, view);
  if (status != P2225ActorDataConversionStatus::Converted) return status;
  ReadP2225ActorProperties(cursor);
  ReadP2225ActorLinks(cursor);
  view.passenger_offset = cursor.offset();
  view.passenger_present = read_passenger(cursor);
  view.passenger_end = cursor.offset();
  return cursor.finished() ? status : P2225ActorDataConversionStatus::Malformed;
}
template <typename ReadPassenger>
inline P2225ActorDataConversionStatus ReadAddPlayerEnvelope(
    std::string_view body, P2225ActorEnvelope& view, ReadPassenger read_passenger) {
  StartGameCursor cursor(body);
  cursor.skip(16);
  cursor.string();
  cursor.var64();
  cursor.string();
  for (unsigned scalar = 0; scalar < 9; ++scalar) cursor.finiteFloat();
  if (!ReadP2225ActorItem(body, cursor, view))
    return P2225ActorDataConversionStatus::Malformed;
  (void)cursor.var32();
  auto status = ReadP2225ActorEnvelopeMetadata(cursor, view);
  if (status != P2225ActorDataConversionStatus::Converted) return status;
  ReadP2225ActorProperties(cursor);
  ReadP2225AbilityData(cursor);
  ReadP2225ActorLinks(cursor);
  view.passenger_offset = cursor.offset();
  view.passenger_present = read_passenger(cursor);
  view.passenger_end = cursor.offset();
  cursor.string();
  cursor.skip(4);
  return cursor.finished() ? status : P2225ActorDataConversionStatus::Malformed;
}
inline P2225ActorDataConversionStatus ReadP2225AddActor(
    std::string_view body, P2225ActorEnvelope& view) {
  return ReadAddActorEnvelope(body, view, ReadP2225PassengerOfBlock);
}
inline P2225ActorDataConversionStatus ReadP2225AddPlayer(
    std::string_view body, P2225ActorEnvelope& view) {
  return ReadAddPlayerEnvelope(body, view, ReadP2225PassengerOfBlock);
}
inline bool ReadP2225AddItemActorPrefix(std::string_view body, StartGameCursor& cursor,
                                        P2225ActorEnvelope& view) {
  cursor.var64();
  cursor.var64();
  if (!cursor.valid() || !ReadP2225ActorItem(body, cursor, view)) return false;
  for (unsigned scalar = 0; scalar < 6; ++scalar) cursor.finiteFloat();
  return cursor.valid();
}
inline P2225ActorDataConversionStatus ReadP2225AddItemActor(
    std::string_view body, P2225ActorEnvelope& view) {
  StartGameCursor cursor(body);
  if (!ReadP2225AddItemActorPrefix(body, cursor, view))
    return P2225ActorDataConversionStatus::Malformed;
  auto status = ReadP2225ActorEnvelopeMetadata(cursor, view);
  if (status != P2225ActorDataConversionStatus::Converted) return status;
  cursor.booleans(1);
  return cursor.finished() ? status : P2225ActorDataConversionStatus::Malformed;
}
inline P2225ActorDataConversionStatus ReadP2225ActorData(
    std::string_view body, P2225ActorEnvelope& view, const P2225MinecartDisplayActor* minecart = nullptr) {
  using Status = P2225ActorDataConversionStatus;
  StartGameCursor cursor(body);
  const auto runtime_id = cursor.var64();
  auto status = ReadP2225ActorEnvelopeMetadata(cursor, view);
  if (status != Status::Converted) return status;
  ReadP2225ActorProperties(cursor);
  cursor.var64();
  if (!cursor.finished()) return Status::Malformed;
  if (minecart) {
    view.actor_type = CanonicalP2225DisplayMinecartType(minecart->actor_type);
    if (runtime_id != minecart->runtime_id || view.actor_type.empty()) return Status::Unsupported;
  }
  return Status::Converted;
}
}  // namespace detail
}  // namespace magicstar::packet_adapters
#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_ACTOR_H_
