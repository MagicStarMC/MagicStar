#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_SOUND_READER_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_SOUND_READER_H_

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"

namespace magicstar::packet_adapters {

enum class SoundConversionStatus {
  Converted,
  Omitted,
  Malformed,
  Unsupported,
  TooLarge
};
inline constexpr std::size_t kP2225SoundBodyBudget = 64U * 1024U;

namespace detail {

inline bool readFiniteSoundFloat(P2225InventoryCursor& cursor) {
  auto bytes = cursor.take(4);
  return bytes.size() == 4 &&
         std::isfinite(std::bit_cast<float>(wire::little32(bytes)));
}

struct P2225LevelSoundEventView {
  std::string_view sound_name;
  std::int32_t extra_data = 0;
  std::string_view entity_type;
  std::string_view entity_unique_id;
  bool is_baby = false;
  bool is_global = false;
  bool has_fire_at_position = false;
};

[[nodiscard]] inline SoundConversionStatus ReadP2225LevelSoundEvent(
    std::string_view body, P2225LevelSoundEventView& output) {
  using Status = SoundConversionStatus;
  if (body.size() > kP2225SoundBodyBudget) return Status::TooLarge;
  P2225InventoryCursor cursor(body);
  const auto sound_name = cursor.slice();
  for (unsigned index = 0; index < 3; ++index) {
    if (!readFiniteSoundFloat(cursor)) return Status::Malformed;
  }
  const auto extra_data = cursor.signed32();
  const auto entity_type = cursor.slice();
  const auto is_baby = cursor.boolean();
  const auto is_global = cursor.boolean();
  const auto entity_unique_id = cursor.take(8);
  const auto has_fire_at_position = cursor.boolean();
  if (has_fire_at_position) {
    for (unsigned index = 0; index < 3; ++index) {
      if (!readFiniteSoundFloat(cursor)) return Status::Malformed;
    }
  }
  if (!cursor.finished()) return Status::Malformed;
  output = {sound_name, extra_data, entity_type, entity_unique_id,
            is_baby, is_global, has_fire_at_position};
  return Status::Converted;
}

struct P2225PlaySoundView {
  std::string_view prefix;
  std::string_view loop_count;
  std::string_view handle;
};

template <typename ReadTail>
[[nodiscard]] inline SoundConversionStatus ReadPlaySoundWithTail(
    std::string_view body, P2225PlaySoundView& output, ReadTail read_tail) {
  using Status = SoundConversionStatus;
  if (body.size() > kP2225SoundBodyBudget) return Status::TooLarge;
  P2225InventoryCursor cursor(body);
  auto name = cursor.slice();
  if (!cursor.valid()) return Status::Malformed;
  if (name.empty() || name.size() > 4096 ||
      name.find('\0') != std::string_view::npos)
    return Status::Unsupported;
  for (unsigned index = 0; index < 3; ++index) (void)cursor.signed32();
  if (!readFiniteSoundFloat(cursor) || !readFiniteSoundFloat(cursor))
    return Status::Malformed;
  const auto loop_start = cursor.offset();
  const auto loops = cursor.signed32();
  const auto loop_bytes = cursor.since(loop_start);
  (void)cursor.boolean();
  const auto handle_start = cursor.offset();
  if (cursor.boolean()) (void)cursor.take(8);
  const auto handle = cursor.since(handle_start);
  if (cursor.boolean() && !readFiniteSoundFloat(cursor))
    return Status::Malformed;
  if (cursor.valid()) read_tail(cursor);
  if (!cursor.finished()) return Status::Malformed;
  if (loops < -1) return Status::Unsupported;
  output = {body.substr(0, loop_start), loop_bytes, handle};
  return Status::Converted;
}

[[nodiscard]] inline SoundConversionStatus ReadP2225PlaySound(
    std::string_view body, P2225PlaySoundView& output) {
  return ReadPlaySoundWithTail(body, output, [](P2225InventoryCursor&) {});
}

struct P2225SoundUpdateView {
  std::string_view handle;
  std::string_view event_type;
  std::string_view parameters;
  std::uint32_t type = 0;
};

[[nodiscard]] inline SoundConversionStatus ReadP2225SoundUpdate(
    std::string_view body, P2225SoundUpdateView& output) {
  using Status = SoundConversionStatus;
  if (body.size() > kP2225SoundBodyBudget) return Status::TooLarge;
  P2225InventoryCursor cursor(body);
  const auto handle = cursor.take(8);
  const auto type_start = cursor.offset();
  const auto type = cursor.var32();
  const auto type_bytes = cursor.since(type_start);
  const auto legacy_type = cursor.byte();
  if (!cursor.valid()) return Status::Malformed;
  if (type > 6 || legacy_type != type) return Status::Unsupported;
  const auto parameters_start = cursor.offset();
  const auto floats = type == 3                             ? 2U
                      : type == 1 || type == 2 || type == 4 ? 1U
                                                            : 0U;
  for (unsigned index = 0; index < floats; ++index) {
    if (!readFiniteSoundFloat(cursor)) return Status::Malformed;
  }
  if (!cursor.finished()) return Status::Malformed;
  output = {handle, type_bytes, cursor.since(parameters_start), type};
  return Status::Converted;
}

[[nodiscard]] inline SoundConversionStatus ReadP2225RecordStarted(
    std::string_view body, std::uint64_t& handle) {
  using Status = SoundConversionStatus;
  if (body.size() > kP2225SoundBodyBudget) return Status::TooLarge;
  PacketCursor cursor(body);
  cursor.vars(3);
  const auto record_handle = cursor.little64();
  if (!cursor.finished()) return Status::Malformed;
  handle = record_handle;
  return Status::Converted;
}

}  // namespace detail
}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_SOUND_READER_H_
