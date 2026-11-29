#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_SOUND_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_SOUND_H_

#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2168/Data/P2168SoundCatalog.h"
#include "MagicStar/PacketAdapters/P2225/P2225SoundReader.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline SoundConversionStatus InspectP2168CommonLevelSoundEvent(
    std::string_view body) {
  detail::P2225LevelSoundEventView view;
  const auto status = detail::ReadP2225LevelSoundEvent(body, view);
  if (status != SoundConversionStatus::Converted) return status;
  // Native writers collapse unnameable sounds to Undefined. There is no
  // target sound to play; do not disconnect for an advisory notification.
  if (view.sound_name == "undefined") return SoundConversionStatus::Omitted;
  if (!detail::IsP2168CommonSoundName(view.sound_name)) {
    return SoundConversionStatus::Unsupported;
  }
  // Only splash has evidence for opaque signed32 data. Leave out other
  // advisory sounds when their additional data cannot be translated safely.
  if (view.sound_name != "splash" && view.extra_data != -1 &&
      view.extra_data != 0) {
    return SoundConversionStatus::Omitted;
  }
  return SoundConversionStatus::Converted;
}

[[nodiscard]] inline SoundConversionStatus ConvertP2225LevelSoundEventToP2168(
    std::string_view body, std::string& output) {
  const auto status = InspectP2168CommonLevelSoundEvent(body);
  if (status != SoundConversionStatus::Converted) return status;
  std::string converted(body);
  output.swap(converted);
  return SoundConversionStatus::Converted;
}

[[nodiscard]] inline SoundConversionStatus ConvertP2225PlaySoundToP2168(
    std::string_view body, std::string& output) {
  detail::P2225PlaySoundView view;
  const auto status = detail::ReadP2225PlaySound(body, view);
  if (status != SoundConversionStatus::Converted) return status;
  // The target starts playback at the beginning under its own listener range.
  // Preserve loops and handle identity so later native sound updates still
  // apply.
  std::string converted(view.prefix);
  converted.append(view.loop_count);
  converted.append(view.handle);
  output.swap(converted);
  return SoundConversionStatus::Converted;
}

[[nodiscard]] inline SoundConversionStatus ConvertP2225SoundUpdateToP2168(
    std::string_view body, std::string& output) {
  detail::P2225SoundUpdateView view;
  const auto status = detail::ReadP2225SoundUpdate(body, view);
  if (status != SoundConversionStatus::Converted) return status;
  std::string converted(view.handle);
  // The pinned 26.40 native serializer repeats the complete selected event in
  // seven union slots, without optional presence bytes. The public SDK's seven
  // Optional fields do not match those native reads and writes.
  for (unsigned index = 0; index < 7; ++index) {
    converted.append(view.event_type);
    converted.append(view.parameters);
  }
  output.swap(converted);
  return SoundConversionStatus::Converted;
}

[[nodiscard]] inline SoundConversionStatus ValidateP2225RecordStartedForP2168(
    std::string_view body) {
  // The target has no advisory packet; playback already carries its handle.
  using Status = SoundConversionStatus;
  std::uint64_t handle;
  const auto status = detail::ReadP2225RecordStarted(body, handle);
  return status == Status::Converted ? Status::Omitted : status;
}

enum class P2168SoundEgressStatus { Converted, Omitted, Rejected };

[[nodiscard]] inline P2168SoundEgressStatus PrepareP2168SoundEgress(
    std::uint32_t packet_id, std::string_view body, std::string& output) {
  using Egress = P2168SoundEgressStatus;
  using Status = SoundConversionStatus;
  switch (packet_id) {
    case 123: {  // LevelSoundEvent
      const auto status = ConvertP2225LevelSoundEventToP2168(body, output);
      if (status == Status::Omitted || status == Status::Unsupported)
        return Egress::Omitted;
      return status == Status::Converted ? Egress::Converted : Egress::Rejected;
    }
    case 86:  // PlaySound
      return ConvertP2225PlaySoundToP2168(body, output) == Status::Converted
                 ? Egress::Converted
                 : Egress::Rejected;
    case 348:  // ClientboundUpdateSoundData
      return ConvertP2225SoundUpdateToP2168(body, output) == Status::Converted
                 ? Egress::Converted
                 : Egress::Rejected;
    case 352:  // RecordStarted
      return ValidateP2225RecordStartedForP2168(body) == Status::Omitted
                 ? Egress::Omitted
                 : Egress::Rejected;
    default:
      return Egress::Rejected;
  }
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_SOUND_H_
