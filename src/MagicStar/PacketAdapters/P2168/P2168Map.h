#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_MAP_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_MAP_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "MagicStar/PacketAdapters/P2225/P2225MapReader.h"

namespace magicstar::packet_adapters {

enum class P2168MapStatus {
  kConverted,
  kProjectedMarkers,
  kMalformed,
  kUnsupported,
  kTooLarge,
};

[[nodiscard]] inline P2168MapStatus ConvertP2225MapToP2168(
    std::string_view body, std::string& output) {
  std::vector<std::size_t> marker_offsets;
  const auto status = detail::ReadP2225Map(
      body, [](auto, auto, auto) { return true; },
      [&marker_offsets](std::uint8_t marker, std::size_t offset) {
        if (marker >= 25 && marker <= 29) marker_offsets.push_back(offset);
      });
  using Read = detail::P2225MapReadStatus;
  if (status == Read::TooLarge) return P2168MapStatus::kTooLarge;
  if (status == Read::Malformed) return P2168MapStatus::kMalformed;
  if (status == Read::Unsupported) return P2168MapStatus::kUnsupported;

  std::string converted(body);
  // New structure icons have no target artwork. Use MarkerSign while retaining
  // the tracked-object pairing, location, label, rotation and original color.
  for (const auto offset : marker_offsets) converted[offset] = 7;
  output.swap(converted);
  return marker_offsets.empty() ? P2168MapStatus::kConverted
                                : P2168MapStatus::kProjectedMarkers;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_MAP_H_
