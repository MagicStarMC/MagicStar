#ifndef MAGICSTAR_PACKET_ADAPTERS_P975_GAMEPLAY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P975_GAMEPLAY_H_

#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P1001/P1001StartGameAdapter.h"
#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/PacketAdapters/Common/ItemUseEvents.h"
#include "MagicStar/PacketAdapters/P2225/P2225CommandEditors.h"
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
    case 114: case 158: case 159: case 161: case 182: case 189: case 300:
    case 303: case 307: case 344:
      return true;
    default: return false;
  }
}

namespace p975_gameplay {
inline void floats(detail::StartGameCursor& c, unsigned count) {
  for (unsigned i = 0; i < count; ++i) c.finiteFloat();
}
inline bool gameType(std::int32_t type) {
  return (type >= 0 && type <= 2) || type == 5 || type == 6;
}
inline bool actorEvent(std::uint8_t event, std::int32_t data) {
  // UseItem, GroundDust and Feed can carry registry-dependent packed values.
  // Hurt data is a damage-cause enum; newer causes require separate evidence.
  if (event == 2) return data >= 0 && data <= 31;
  if ((event == 39 && data == 7) || (event == 63 && data == 1) ||
      (event == 64 && data == 2)) return true;
  // Both protocols use the byte-sized resulting stack count for this event.
  if (event == 69) return data >= 0 && data <= 255;
  return data == 0 && ((event >= 1 && event <= 8) ||
      (event >= 10 && event <= 37) || event == 39 || event == detail::kFeedActorEvent ||
      (event >= 60 && event <= 65) || (event >= 67 && event <= 81));
}
inline bool easing(std::string_view value) {
  constexpr std::string_view names[] = {"linear", "spring", "in_quad", "out_quad",
      "in_out_quad", "in_cubic", "out_cubic", "in_out_cubic", "in_quart",
      "out_quart", "in_out_quart", "in_quint", "out_quint", "in_out_quint",
      "in_sine", "out_sine", "in_out_sine", "in_expo", "out_expo", "in_out_expo",
      "in_circ", "out_circ", "in_out_circ", "in_bounce", "out_bounce",
      "in_out_bounce", "in_back", "out_back", "in_out_back", "in_elastic",
      "out_elastic", "in_out_elastic"};
  for (auto name : names) if (name == value) return true;
  return false;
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
  detail::StartGameCursor c(body);
  bool supported = true;
  const auto scalars = [&](unsigned count) { p975_gameplay::floats(c, count); };
  const auto optionalScalars = [&](unsigned count) { if (c.boolean()) scalars(count); };
  const auto optionalBool = [&]() { if (c.boolean()) c.boolean(); };
  const auto strings = [&]() {
    const auto count = c.count(c.var32(), 1);
    for (std::uint32_t i = 0; i < count && c.valid(); ++i) c.string();
  };
  switch (id) {
    case 17: c.var64(); c.var64(); break;
    case 18:
      c.var64(); supported = c.byte() <= 3; scalars(3); c.skip(3); break;
    case 27: {
      const auto actor = c.var64(); auto event = c.byte(); auto data = c.signed32();
      supported = actor != 0 && p975_gameplay::actorEvent(event, data);
      optionalScalars(3); break;
    }
    case 28: {
      c.var64(); const auto operation = c.byte(); const auto effect = c.signed32();
      supported = operation >= 1 && operation <= 3 && effect >= 1 && effect <= 37;
      c.signed32(); c.boolean(); c.signed32(); c.var64(); c.boolean(); break;
    }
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
    case 300: {
      if (c.boolean()) {
        c.skip(4);
        if (c.boolean()) { supported = c.byte() <= 31; scalars(1); }
        optionalScalars(3); optionalScalars(2); optionalScalars(3);
        optionalScalars(2); optionalScalars(3); optionalBool(); c.boolean();
      }
      optionalBool();
      if (c.boolean()) { optionalScalars(3); optionalScalars(3); }
      if (c.boolean()) { optionalScalars(3); c.skip(8); }
      optionalBool();
      if (c.boolean()) {
        scalars(2); const auto size = c.var32(); const auto start = c.offset(); c.skip(size);
        if (c.valid()) supported = p975_gameplay::easing(body.substr(start, size)) && supported;
        c.boolean();
      }
      // 975 uses optional spline fields; source writes plain fields. Never
      // pass a source spline through under the common outer packet ID.
      if (c.boolean()) return c.valid() ? P975GameplayStatus::Unsupported : P975GameplayStatus::Invalid;
      if (c.boolean()) c.skip(8);
      optionalBool(); break;
    }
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
  const auto status = InspectP975NativeGameplayBody(id, body);
  if (status != P975GameplayStatus::Converted) return status;
  std::string converted(body);
  output.swap(converted);
  return P975GameplayStatus::Converted;
}

} // namespace magicstar::packet_adapters

#endif // MAGICSTAR_PACKET_ADAPTERS_P975_GAMEPLAY_H_
