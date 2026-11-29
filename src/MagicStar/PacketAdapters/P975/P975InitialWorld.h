#ifndef MAGICSTAR_PACKET_ADAPTERS_P975_INITIAL_WORLD_H_
#define MAGICSTAR_PACKET_ADAPTERS_P975_INITIAL_WORLD_H_

#include <limits>
#include "MagicStar/PacketAdapters/P1001/P1001StartGameAdapter.h"
#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters {

enum class DimensionData975Status { Converted, Malformed, Unsupported, TooLarge };

[[nodiscard]] inline DimensionData975Status ConvertP2225DimensionDataToP975(
    std::string_view body, std::string& output) {
  using Status = DimensionData975Status;
  constexpr std::size_t budget = 1024U * 1024U;
  if (body.size() > budget) return Status::TooLarge;
  detail::StartGameCursor cursor(body);
  auto count = cursor.var32();
  if (!cursor.valid() || count > 256 || cursor.count(count, 24) != count) return Status::Malformed;
  std::string converted(body.substr(0, cursor.offset()));
  bool unsupported = false;
  for (std::uint32_t index = 0; index < count && cursor.valid(); ++index) {
    auto name_start = cursor.offset();
    cursor.string();
    auto name_end = cursor.offset();
    auto minimum = cursor.signed32();
    auto range = cursor.signed32();
    auto common_start = cursor.offset();
    cursor.vars(2);
    auto common_end = cursor.offset();
    cursor.skip(16); // p975 predates the pack UUID.
    auto biome_size = cursor.var32();
    cursor.skip(biome_size);
    auto cloud_height = cursor.signed32();
    auto render_clouds = cursor.boolean();
    if (!cursor.valid()) return Status::Malformed;
    auto maximum = static_cast<std::int64_t>(minimum) + range;
    if (range <= 0 || maximum > std::numeric_limits<std::int32_t>::max() ||
        maximum < std::numeric_limits<std::int32_t>::min() ||
        biome_size != 0 || cloud_height != 0 || render_clouds) {
      unsupported = true;
      continue;
    }
    converted.append(body.substr(name_start, name_end - name_start));
    auto append_signed = [&](std::int32_t value) {
      auto bits = std::bit_cast<std::uint32_t>(value);
      wire::appendVarUInt32(converted, (bits << 1) ^ (0U - (bits >> 31)));
    };
    // Cloudburst v975 writes maximum before minimum, unlike the p2225 pair.
    append_signed(static_cast<std::int32_t>(maximum));
    append_signed(minimum);
    converted.append(body.substr(common_start, common_end - common_start));
  }
  if (!cursor.finished()) return Status::Malformed;
  if (unsupported) return Status::Unsupported;
  if (converted.size() > budget) return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}

} // namespace magicstar::packet_adapters
#endif // MAGICSTAR_PACKET_ADAPTERS_P975_INITIAL_WORLD_H_
