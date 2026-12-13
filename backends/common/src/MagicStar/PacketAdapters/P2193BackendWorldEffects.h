#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/P2168NativeBootstrap.h"
#include "MagicStar/PacketAdapters/P2193BlockProjectionToP2225.h"
#include "MagicStar/PacketAdapters/P2193ItemToP2225.h"
#include "MagicStar/PacketAdapters/P2193TrackingDiagnostics.h"
#include "MagicStar/PacketAdapters/P2225LegacyLevelEvent.h"
#include "MagicStar/PacketAdapters/P2225SoundReader.h"

namespace magicstar::packet_adapters {
namespace detail {

inline constexpr std::size_t kP2193BackendWorldEffectsBodyBudget = 64 * 1024;

inline void ReadWorldEffectPosition(PacketCursor& cursor) {
  for (unsigned component = 0; component < 3; ++component) (void)cursor.finiteFloat();
}

[[nodiscard]] inline bool ValidateP2193BackendLevelSoundEvent(std::string_view body) {
  P2225LevelSoundEventView sound;
  if (ReadP2225LevelSoundEvent(body, sound) != SoundConversionStatus::Converted ||
      sound.extra_data != -1 || sound.entity_type.find('\0') != std::string_view::npos) return false;

  // These shared sound names use the captured no-extra-data value without any registry IDs.
  return sound.sound_name == "spawn" || sound.sound_name == "pop" ||
         sound.sound_name == "burp" || sound.sound_name == "disappeared" ||
         sound.sound_name == "armor.equip_iron" ||
         sound.sound_name == "armor.equip_generic" || sound.sound_name == "mob.warning";
}

[[nodiscard]] inline bool ValidateP2193BackendActorLink(std::string_view body) {
  PacketCursor cursor(body);
  (void)cursor.signed64();
  (void)cursor.signed64();
  const auto linkType = cursor.byte();
  cursor.booleans(2);
  (void)cursor.finiteFloat();
  return cursor.finished() && linkType <= 2;
}

[[nodiscard]] inline bool ValidateP2193BackendTitle(std::string_view body) {
  PacketCursor cursor(body);
  const auto action = cursor.signed32();
  cursor.string();
  cursor.vars(3);  // Fade-in, stay and fade-out durations.
  for (unsigned field = 0; field < 3; ++field) cursor.string();
  return cursor.finished() && action >= 0 && action <= 8;
}

[[nodiscard]] inline bool ValidateP2193BackendPlayerLocation(std::string_view body) {
  if (!ValidateP2193PlayerLocation(body)) return false;

  PacketCursor cursor(body);
  (void)cursor.signed64();
  if (cursor.var32() == 1) return true;
  (void)cursor.signed32();
  ReadWorldEffectPosition(cursor);
  return cursor.finished();
}

[[nodiscard]] inline bool ValidateP2193BackendLocatorBar(std::string_view body) {
  constexpr std::uint32_t kKnownUpdateFlags = 0x3f;
  constexpr std::size_t kMinWaypointBytes = 16 + 4 + 7 + 1;
  PacketCursor cursor(body);
  const auto waypointCount = cursor.count(cursor.var32(), kMinWaypointBytes);
  for (std::uint32_t index = 0; index < waypointCount && cursor.valid(); ++index) {
    cursor.skip(16);  // Group handle.
    if ((cursor.little32() & ~kKnownUpdateFlags) != 0) return false;
    // Update flags can describe cleared fields, so read each independent presence byte.
    if (cursor.boolean()) (void)cursor.boolean();
    if (cursor.boolean()) {
      ReadWorldEffectPosition(cursor);
      (void)cursor.signed32();  // Dimension ID.
    }
    if (cursor.boolean() && cursor.readString().find('\0') != std::string_view::npos) return false;
    if (cursor.boolean()) {
      (void)cursor.finiteFloat();
      (void)cursor.finiteFloat();
    }
    if (cursor.boolean()) (void)cursor.little32();
    if (cursor.boolean()) (void)cursor.boolean();
    if (cursor.boolean()) (void)cursor.signed64();
    if (cursor.byte() > 3) return false;
  }
  return cursor.finished();
}

}  // namespace detail

[[nodiscard]] inline P2193InventoryStatus ConvertP2193BackendActorEventToP2225(
    std::string_view body, std::string& output, const P2193ToP2225ItemBinding& binding) {
  using Status = P2193InventoryStatus;
  if (body.size() > detail::kP2193BackendWorldEffectsBodyBudget) return Status::TooLarge;
  detail::PacketCursor cursor(body);
  const auto runtime = cursor.var64();
  const auto event = cursor.byte();
  const auto dataOffset = cursor.offset();
  const auto data = cursor.signed32();
  const auto positionOffset = cursor.offset();
  if (cursor.boolean()) detail::ReadWorldEffectPosition(cursor);
  if (runtime == 0 || !cursor.finished()) return Status::Malformed;

  constexpr std::uint8_t kFeed = 57;
  if (event == kFeed && data != 0) {
    const auto packed = std::bit_cast<std::uint32_t>(data);
    const auto item = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(packed >> 16));
    const auto mapped = binding.ToClientItemId(item);
    if ((packed & 0xffffU) != 0 || !mapped) return Status::Unsupported;
    const auto bits = static_cast<std::uint32_t>(static_cast<std::uint16_t>(*mapped)) << 16;
    std::string converted(body.substr(0, dataOffset));
    wire::appendVarUInt32(converted, (bits << 1) ^ (0U - (bits >> 31)));
    converted.append(body.substr(positionOffset));
    output.swap(converted);
    return Status::Converted;
  }
  if (!IsP2168ActorEvent(event, data)) return Status::Unsupported;
  output = std::string(body);
  return Status::Converted;
}

[[nodiscard]] inline LegacyLevelEventStatus ConvertP2193BackendLevelEventToP2225(
    std::string_view body, std::string& output) {
  using Status = LegacyLevelEventStatus;
  std::string converted;
  const auto status = detail::ConvertP2225LevelEventBody<ProjectP2193ExactBlockNetworkIdToP2225>(
      body, converted);
  if (status != Status::kValidated) return status;

  detail::PacketCursor cursor(body);
  const auto event = cursor.signed32();
  cursor.skip(3 * 4);
  const auto eventData = cursor.signed32();
  // The startup capture establishes full-strength start and zero-data stop rain events.
  if (event != 2001 && !(event == 3001 && eventData == 65535) &&
      !(event == 3003 && eventData == 0)) return Status::kUnsupported;

  output.swap(converted);
  return Status::kValidated;
}

[[nodiscard]] inline bool ValidateP2193BackendWorldEffectsEgressBody(
    std::uint32_t id, std::string_view body) {
  if (body.size() > detail::kP2193BackendWorldEffectsBodyBudget) return false;
  switch (id) {
  case 41: return detail::ValidateP2193BackendActorLink(body);
  case 42: {
    detail::PacketCursor cursor(body);
    (void)cursor.signed32();
    return cursor.finished();
  }
  case 88: return detail::ValidateP2193BackendTitle(body);
  case 123: return detail::ValidateP2193BackendLevelSoundEvent(body);
  case 326: return detail::ValidateP2193BackendPlayerLocation(body);
  case 341: return detail::ValidateP2193BackendLocatorBar(body);
  default: return false;
  }
}

}  // namespace magicstar::packet_adapters
