#ifndef MAGICSTAR_PACKET_ADAPTERS_P975_CAMERA_H_
#define MAGICSTAR_PACKET_ADAPTERS_P975_CAMERA_H_

#include "MagicStar/PacketAdapters/P2225/P2225CameraPresets.h"

namespace magicstar::packet_adapters {

// P975 has the P1001 optional preset schema. Inherited starting rotation and
// nonempty starting rotations remain unsupported by the bounded shared parser.
[[nodiscard]] inline CameraPresetsStatus ConvertP2225CameraPresetsToP975(
    std::string_view body, std::string& output) {
  return convertP2225CameraPresetsToP1001(body, output);
}

// P975 spline definitions have optional SplineType and older keyframe easing.
// An empty registry is invariant; nonempty registries require conversion.
[[nodiscard]] inline CameraPresetsStatus ConvertP2225CameraSplineToP975(
    std::string_view body, std::string& output) {
  if (body.size() > 1024U * 1024U) return CameraPresetsStatus::TooLarge;
  detail::CameraCursor c(body);
  const auto count = c.var32();
  if (!c.valid) return CameraPresetsStatus::Malformed;
  if (count != 0) return CameraPresetsStatus::Unsupported;
  if (c.offset != body.size()) return CameraPresetsStatus::Malformed;
  std::string converted(body);
  output.swap(converted);
  return CameraPresetsStatus::Converted;
}

} // namespace magicstar::packet_adapters

#endif // MAGICSTAR_PACKET_ADAPTERS_P975_CAMERA_H_
