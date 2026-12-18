#ifndef MAGICSTAR_PACKET_ADAPTERS_P975_CAMERA_H_
#define MAGICSTAR_PACKET_ADAPTERS_P975_CAMERA_H_

#include "MagicStar/PacketAdapters/P2225/P2225CameraMotion.h"
#include "MagicStar/PacketAdapters/P2225/P2225CameraPresets.h"

namespace magicstar::packet_adapters {

// P975 has the P1001 optional preset schema. Inherited starting rotation and
// nonempty starting rotations remain unsupported by the bounded shared parser.
[[nodiscard]] inline CameraPresetsStatus ConvertP2225CameraPresetsToP975(
    std::string_view body, std::string& output) {
  return convertP2225CameraPresetsToP1001(body, output);
}

[[nodiscard]] inline CameraPresetsStatus ConvertP2225CameraSplineToP975(
    std::string_view body, std::string& output) {
  if (body.size() > 1024U * 1024U) return CameraPresetsStatus::TooLarge;
  if (!ValidateCameraSplineDefinitions(body)) return CameraPresetsStatus::Malformed;
  std::string converted(body);
  output.swap(converted);
  return CameraPresetsStatus::Converted;
}

} // namespace magicstar::packet_adapters

#endif // MAGICSTAR_PACKET_ADAPTERS_P975_CAMERA_H_
