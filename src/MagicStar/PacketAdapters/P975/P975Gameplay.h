#ifndef MAGICSTAR_PACKET_ADAPTERS_P975_GAMEPLAY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P975_GAMEPLAY_H_

#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P1001/P1001StartGameAdapter.h"
#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/PacketAdapters/Common/ItemUseEvents.h"
#include "MagicStar/PacketAdapters/Common/LegacyMobEffect.h"
#include "MagicStar/PacketAdapters/P2225/P2225CameraMotion.h"
#include "MagicStar/PacketAdapters/P2225/P2225CommandEditors.h"
#include "MagicStar/PacketAdapters/P2225/P2225Emote.h"
#include "MagicStar/PacketAdapters/P2225/P2225MovementRequests.h"

namespace magicstar::packet_adapters {

enum class P975GameplayStatus { Converted, Invalid, Unsupported, CapacityExceeded };
inline constexpr std::size_t kP975GameplayBodyBudget = 1024U * 1024U;

// Each entry was compared separately in gophertunnel v1.56.0 and
// v1.63.1-0.20261110114853-312cf3a12c0e. These are trusted native S2C
// schemas; numeric item/block identities and unverified variants are excluded.
[[nodiscard]] inline bool IsP975NativeGameplayPacket(std::uint32_t id) {
  switch (id) {
    case 17: case 18: case 27: case 28: case 36: case 40: case 41: case 61:
    case 66: case 73: case 79: case 96: case 105: case 149: case 151: case 157:
    case 114: case 138: case 158: case 159: case 161: case 182: case 189: case 300:
    case 303: case 307: case 344:
      return true;
    default: return false;
  }
}

namespace p975_gameplay {
inline void floats(detail::StartGameCursor& c, unsigned count) {
  for (unsigned i = 0; i < count; ++i) c.finiteFloat();
}
struct AbsoluteMoveFlags {
  std::size_t offset;
  std::uint8_t value;
};
inline AbsoluteMoveFlags readAbsoluteMove(detail::StartGameCursor& c) {
  if (c.var64() == 0) c.invalidate();
  const AbsoluteMoveFlags flags{c.offset(), c.byte()};
  floats(c, 3);
  c.skip(3); // Each rotation occupies the full range of one byte.
  return flags;
}
inline bool gameType(std::int32_t type) {
  return (type >= 0 && type <= 2) || type == 5 || type == 6;
}
inline bool actorEvent(std::uint8_t event, std::int32_t data) {
  // UseItem, GroundDust and Feed can carry registry-dependent packed values.
  // Campfire and SoulCampfire are shared through 33. At 34 the historical
  // damage tables disagree between the All sentinel and MaceSmash.
  if (event == 2) return data >= 0 && data <= 33;
  if ((event == 39 && data == 7) || (event == 63 && data == 1) ||
      (event == 64 && data == 2)) return true;
  // Both protocols use the byte-sized resulting stack count for this event.
  if (event == 69) return data >= 0 && data <= 255;
  return data == 0 && ((event >= 1 && event <= 8) ||
      (event >= 10 && event <= 37) || event == 39 || event == detail::kFeedActorEvent ||
      (event >= 60 && event <= 65) || (event >= 67 && event <= 81));
}
} // namespace p975_gameplay

[[nodiscard]] inline bool ValidateLegacyDimensionAck(std::string_view body) {
  const auto action = ReadP2225PlayerActionBody(body);
  return action && action->runtime_id != 0 && action->action == 14;
}

[[nodiscard]] inline P975GameplayStatus InspectP975NativeGameplayBody(
    std::uint32_t id, std::string_view body) {
  if (body.size() > kP975GameplayBodyBudget)
    return P975GameplayStatus::CapacityExceeded;
  if (!IsP975NativeGameplayPacket(id)) return P975GameplayStatus::Unsupported;
  if (id == 138) return ValidateEmoteBroadcast(body) ? P975GameplayStatus::Converted : P975GameplayStatus::Invalid;
  detail::StartGameCursor c(body);
  bool supported = true;
  const auto scalars = [&](unsigned count) { p975_gameplay::floats(c, count); };
  const auto optionalScalars = [&](unsigned count) { if (c.boolean()) scalars(count); };
  const auto strings = [&]() {
    const auto count = c.count(c.var32(), 1);
    for (std::uint32_t i = 0; i < count && c.valid(); ++i) c.string();
  };
  switch (id) {
    case 17: c.var64(); c.var64(); break;
    case 18: supported = p975_gameplay::readAbsoluteMove(c).value <= 3; break;
    case 27: {
      const auto actor = c.var64(); auto event = c.byte(); auto data = c.signed32();
      supported = actor != 0 && p975_gameplay::actorEvent(event, data);
      optionalScalars(3); break;
    }
    case 28: supported = ReadLegacyMobEffect(c, 975).supported; break;
    case 36:
      return ValidateLegacyDimensionAck(body) ? P975GameplayStatus::Converted : P975GameplayStatus::Invalid;
    case 40: c.var64(); scalars(3); c.var64(); break;
    case 41:
      c.var64(); c.var64(); supported = c.byte() <= 2;
      c.booleans(2); scalars(1); break;
    case 61: {
      const auto dimension = c.signed32(); supported = dimension >= 0 && dimension <= 2;
      scalars(3); c.boolean(); if (c.boolean()) c.skip(4); break;
    }
    case 66: scalars(3); c.signed32(); break;
    case 73: c.var64(); c.var64(); break;
    case 79:
      return detail::ValidatePlayerCommandOutput(body) ? P975GameplayStatus::Converted : P975GameplayStatus::Invalid;
    case 96: {
      const auto actorType = c.signed32();
      // The pinned ActorType tables share all other native assignments.
      // Sulfur Cube was renumbered; the 975 actor policy excludes it.
      supported = actorType >= 0 && actorType != 154 && actorType != 921 &&
          actorType != 199579 && actorType != 4194460;
      break;
    }
    case 105: supported = p975_gameplay::gameType(c.signed32()); break;
    case 114: // UpdateSoftEnum: shared name, choice list, and action.
      c.string(); strings(); supported = c.byte() <= 2; break;
    case 149: {
      const auto count = c.count(c.var32(), 3);
      for (std::uint32_t i = 0; i < count && c.valid(); ++i) {
        const auto slot = c.signed32();
        supported = slot >= 0 && slot <= 4 && supported; c.skip(2);
      }
      break;
    }
    case 151:
      supported = p975_gameplay::gameType(c.signed32()); c.var64(); c.var64(); break;
    case 157: c.var64(); scalars(3); c.boolean(); break;
    case 158: {
      c.string(); c.string(); c.string(); c.skip(4); c.string(); scalars(1);
      const auto count = c.count(c.var32(), 1);
      for (std::uint32_t i = 0; i < count && c.valid(); ++i) c.var64();
      break;
    }
    case 159: {
      scalars(2); auto type = c.byte(); auto action = c.byte();
      supported = type <= 1 && action <= 1; break;
    }
    case 161:
      supported = c.byte() <= 1; scalars(8); optionalScalars(1);
      c.boolean(); c.var64(); break;
    case 182:
      c.var64(); c.string(); c.boolean(); c.string(); c.signed32(); scalars(1); break;
    case 189: c.string(); strings(); break;
    case 303: c.vars(3); c.boolean(); break;
    case 307:
      return ValidateP2168InventoryOptions(body) ? P975GameplayStatus::Converted : P975GameplayStatus::Invalid;
    case 344: {
      const auto clockState = [&]() { c.signed32(); c.boolean(); };
      const auto markers = [&]() {
        const auto count = c.count(c.var32(), 4);
        for (std::uint32_t i = 0; i < count && c.valid(); ++i) {
          c.var64(); c.string(); c.signed32();
          if (c.boolean()) c.skip(4);
        }
      };
      switch (c.var32()) {
        case 0: {
          const auto count = c.count(c.var32(), 3);
          for (std::uint32_t i = 0; i < count && c.valid(); ++i) { c.var64(); clockState(); }
          break;
        }
        case 1: {
          const auto count = c.count(c.var32(), 5);
          for (std::uint32_t i = 0; i < count && c.valid(); ++i) {
            c.var64(); c.string(); clockState(); markers();
          }
          break;
        }
        case 2: c.var64(); markers(); break;
        case 3: {
          c.var64();
          const auto count = c.count(c.var32(), 1);
          for (std::uint32_t i = 0; i < count && c.valid(); ++i) c.var64();
          break;
        }
        default: return c.valid() ? P975GameplayStatus::Unsupported : P975GameplayStatus::Invalid;
      }
      break;
    }
    case 300:
      return ValidateP2225CameraInstruction(body) ? P975GameplayStatus::Converted : P975GameplayStatus::Invalid;
    default: return P975GameplayStatus::Unsupported;
  }
  if (!c.finished()) return P975GameplayStatus::Invalid;
  return supported ? P975GameplayStatus::Converted : P975GameplayStatus::Unsupported;
}

[[nodiscard]] inline bool ValidateP975NativeGameplayBody(
    std::uint32_t id, std::string_view body) {
  return InspectP975NativeGameplayBody(id, body) == P975GameplayStatus::Converted;
}

[[nodiscard]] inline P975GameplayStatus ConvertP2225GameplayToP975(
    std::uint32_t id, std::string_view body, std::string& output) {
  if (id == 18) {
    if (body.size() > kP975GameplayBodyBudget) return P975GameplayStatus::CapacityExceeded;
    detail::StartGameCursor c(body);
    const auto flags = p975_gameplay::readAbsoluteMove(c);
    if (!c.finished()) return P975GameplayStatus::Invalid;
    if (flags.value > 15) return P975GameplayStatus::Unsupported;
    // Through 975 only OnGround and Teleport exist. ForceMove and
    // ForceCompletion have no legacy equivalent.
    std::string converted(body);
    converted[flags.offset] = static_cast<char>(flags.value & 3);
    output.swap(converted);
    return P975GameplayStatus::Converted;
  }
  const auto status = InspectP975NativeGameplayBody(id, body);
  if (status != P975GameplayStatus::Converted) return status;
  std::string converted(body);
  output.swap(converted);
  return P975GameplayStatus::Converted;
}

} // namespace magicstar::packet_adapters

#endif // MAGICSTAR_PACKET_ADAPTERS_P975_GAMEPLAY_H_
