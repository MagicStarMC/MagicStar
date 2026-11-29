#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225SoundReader.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline SoundConversionStatus convertP2225PlaySoundToP1001(
    std::string_view body, std::string& output) {
  using Status = SoundConversionStatus;
  detail::P2225PlaySoundView view;
  const auto status = detail::ReadP2225PlaySound(body, view);
  if (status != Status::Converted) {
    return status;
  }
  // Old clients can play once from the beginning under their own listener
  // range. Keep the handle so native jukebox ejection can still stop that exact
  // sound.
  std::string converted(view.prefix);
  converted.append(view.handle);
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline SoundConversionStatus convertP2225SoundUpdateToP1001(
    std::string_view body, std::string& output) {
  using Status = SoundConversionStatus;
  detail::P2225SoundUpdateView view;
  const auto status = detail::ReadP2225SoundUpdate(body, view);
  if (status != Status::Converted) {
    return status;
  }
  // p1001 only defines Stop. The other six controls have no legacy handle
  // operation.
  if (view.type != 0) {
    return Status::Omitted;
  }
  std::string converted(view.handle);
  converted.append("\x04Stop", 5);
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline SoundConversionStatus validateP2225RecordStartedForP1001(
    std::string_view body) {
  // Playback and handle identity already travel in PlaySound; this notification
  // is new.
  using Status = SoundConversionStatus;
  std::uint64_t handle;
  const auto status = detail::ReadP2225RecordStarted(body, handle);
  return status == Status::Converted ? Status::Omitted : status;
}

}  // namespace magicstar::packet_adapters
