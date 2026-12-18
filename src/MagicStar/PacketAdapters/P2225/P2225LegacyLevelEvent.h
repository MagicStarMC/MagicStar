#pragma once

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/Common/ItemUseEvents.h"
#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters {

enum class LegacyLevelEventStatus {
  kValidated,
  kMalformed,
  kUnsupported,
  kTooLarge,
  kOmitted,
};

namespace detail {

[[nodiscard]] inline LegacyLevelEventStatus ConvertP2225LevelEventBody(
    std::string_view body, std::string& output, auto projectBlock, const auto& resolveItem) {
  constexpr std::size_t kBodyBudget = 64 * 1024;
  if (body.size() > kBodyBudget) {
    return LegacyLevelEventStatus::kTooLarge;
  }

  PacketCursor cursor(body);
  const auto event_id = cursor.signed32();
  if (!cursor.valid()) return LegacyLevelEventStatus::kMalformed;
  for (unsigned index = 0; index < 3; ++index) {
    const auto component = cursor.readBytes(4);
    if (!cursor.valid() ||
        !std::isfinite(std::bit_cast<float>(wire::little32(component)))) {
      return LegacyLevelEventStatus::kMalformed;
    }
  }
  const auto data_offset = cursor.offset();
  const auto event_data = cursor.signed32();
  if (!cursor.finished()) {
    return LegacyLevelEventStatus::kMalformed;
  }

  switch (event_id) {
    case 0x400e: { // Legacy particle mask | IconCrack. Zero is not an item here.
      if (!event_data) return LegacyLevelEventStatus::kUnsupported;
      const auto item = ProjectPackedItemData(event_data, resolveItem);
      if (!item) return LegacyLevelEventStatus::kUnsupported;
      if (*item == event_data) break;
      const auto bits = std::bit_cast<std::uint32_t>(*item);
      std::string target(body.substr(0, data_offset));
      wire::appendVarUInt32(target, (bits << 1) ^ (0U - (bits >> 31)));
      output.swap(target);
      return LegacyLevelEventStatus::kValidated;
    }
    case 2001:
    case 2021: {
      // Particle appearance uses the strict projection, not a terrain alias.
      const auto source_block = std::bit_cast<std::uint32_t>(event_data);
      const auto target_block = projectBlock(source_block);
      if (!target_block) return LegacyLevelEventStatus::kUnsupported;
      if (*target_block != source_block) {
        std::string target(body.substr(0, data_offset));
        const auto bits = *target_block;
        wire::appendVarUInt32(target, (bits << 1) ^ (0U - (bits >> 31)));
        output.swap(target);
        return LegacyLevelEventStatus::kValidated;
      }
      break;
    }
    case 2015:
      // Only the observed bubble payload has been checked on both versions.
      if (event_data != 8) return LegacyLevelEventStatus::kUnsupported;
      break;
    case 1051:
    case 2025:
    case 3601:
      if (event_data != 0) return LegacyLevelEventStatus::kUnsupported;
      break;
    case 3600:
    case 3602:
      // Cracking speed can exceed 65535 for blocks broken in less than a tick.
      if (event_data < 0) return LegacyLevelEventStatus::kUnsupported;
      break;
    case 2029:
      // Omit Fizz visuals until the event data has a proven target mapping.
      return LegacyLevelEventStatus::kOmitted;
    case 3001:
    case 3002:
    case 3003:
    case 3004:
      break;
    default:
      return LegacyLevelEventStatus::kUnsupported;
  }
  output.assign(body);
  return LegacyLevelEventStatus::kValidated;
}

[[nodiscard]] inline LegacyLevelEventStatus InspectLegacySleepingPlayers(
    PacketCursor& cursor) {
  // The native event writes bare network-NBT children, without a root compound
  // or a byte-length prefix. Parse every supported Int before applying policy.
  std::array<std::string_view, 3> names;
  std::array<std::int32_t, 3> values;
  for (std::size_t index = 0; index < names.size(); ++index) {
    const auto tag_type = cursor.byte();
    if (!cursor.valid() || tag_type == 0) {
      return LegacyLevelEventStatus::kMalformed;
    }
    if (tag_type != 3) {
      return LegacyLevelEventStatus::kUnsupported;
    }
    names[index] = cursor.readString();
    values[index] = cursor.signed32();
    if (!cursor.valid()) {
      return LegacyLevelEventStatus::kMalformed;
    }
  }
  const auto end_tag = cursor.byte();
  if (!cursor.finished() || end_tag != 0) {
    return LegacyLevelEventStatus::kMalformed;
  }

  unsigned seen = 0;
  for (std::size_t index = 0; index < names.size(); ++index) {
    unsigned field = 0;
    if (names[index] == "ableToSleep") {
      field = 1;
      if (values[index] != 0 && values[index] != 1) {
        return LegacyLevelEventStatus::kUnsupported;
      }
    } else if (names[index] == "overworldPlayerCount") {
      field = 2;
      if (values[index] < 0) {
        return LegacyLevelEventStatus::kUnsupported;
      }
    } else if (names[index] == "sleepingPlayerCount") {
      field = 4;
      if (values[index] < 0) {
        return LegacyLevelEventStatus::kUnsupported;
      }
    } else {
      return LegacyLevelEventStatus::kUnsupported;
    }
    if ((seen & field) != 0) {
      return LegacyLevelEventStatus::kUnsupported;
    }
    seen |= field;
  }
  return LegacyLevelEventStatus::kValidated;
}

[[nodiscard]] inline LegacyLevelEventStatus InspectLegacyBlockExplosion(
    PacketCursor& cursor) {
  constexpr std::size_t kPositionBudget = 4096;
  // Native save emits unordered compound children without a root wrapper.
  // Defer the position-count check because size may follow the positions.
  std::array<std::uint8_t, kPositionBudget> position_axes{};
  unsigned seen = 0;
  std::int32_t position_count = 0;
  for (;;) {
    const auto tag_type = cursor.byte();
    if (!cursor.valid()) return LegacyLevelEventStatus::kMalformed;
    if (tag_type == 0) break;
    if (tag_type != 3 && tag_type != 5) {
      return LegacyLevelEventStatus::kUnsupported;
    }
    const auto name = cursor.readString();
    if (!cursor.valid()) return LegacyLevelEventStatus::kMalformed;
    unsigned field = 0;
    if (name == "size") {
      if (tag_type != 3) return LegacyLevelEventStatus::kUnsupported;
      position_count = cursor.signed32();
      if (!cursor.valid()) return LegacyLevelEventStatus::kMalformed;
      if (position_count < 0) return LegacyLevelEventStatus::kUnsupported;
      if (static_cast<std::size_t>(position_count) > kPositionBudget) {
        return LegacyLevelEventStatus::kTooLarge;
      }
      field = 16;
    } else {
      if (tag_type != 5) return LegacyLevelEventStatus::kUnsupported;
      const auto bytes = cursor.readBytes(4);
      if (!cursor.valid()) return LegacyLevelEventStatus::kMalformed;
      const auto value = std::bit_cast<float>(wire::little32(bytes));
      if (!std::isfinite(value)) return LegacyLevelEventStatus::kMalformed;
      if (name == "originX") {
        field = 1;
      } else if (name == "originY") {
        field = 2;
      } else if (name == "originZ") {
        field = 4;
      } else if (name == "radius") {
        if (value < 0) return LegacyLevelEventStatus::kUnsupported;
        field = 8;
      } else {
        if (name.size() < 5 || !name.starts_with("pos")) {
          return LegacyLevelEventStatus::kUnsupported;
        }
        unsigned axis = 0;
        switch (name.back()) {
          case 'x':
            axis = 1;
            break;
          case 'y':
            axis = 2;
            break;
          case 'z':
            axis = 4;
            break;
          default:
            return LegacyLevelEventStatus::kUnsupported;
        }
        const auto digits = name.substr(3, name.size() - 4);
        if (digits.size() > 1 && digits.front() == '0') {
          return LegacyLevelEventStatus::kUnsupported;
        }
        std::size_t index = 0;
        for (const char digit : digits) {
          if (digit < '0' || digit > '9') {
            return LegacyLevelEventStatus::kUnsupported;
          }
          const auto component = static_cast<unsigned>(digit - '0');
          if (index > (kPositionBudget - 1 - component) / 10) {
            return LegacyLevelEventStatus::kUnsupported;
          }
          index = index * 10 + component;
        }
        if ((position_axes[index] & axis) != 0) {
          return LegacyLevelEventStatus::kUnsupported;
        }
        position_axes[index] |= static_cast<std::uint8_t>(axis);
        continue;
      }
    }
    if ((seen & field) != 0) return LegacyLevelEventStatus::kUnsupported;
    seen |= field;
  }
  if (!cursor.finished()) return LegacyLevelEventStatus::kMalformed;
  if (seen != 31) return LegacyLevelEventStatus::kUnsupported;
  for (std::size_t index = 0; index < position_axes.size(); ++index) {
    const auto expected =
        index < static_cast<std::size_t>(position_count) ? 7 : 0;
    if (position_axes[index] != expected) {
      return LegacyLevelEventStatus::kUnsupported;
    }
  }
  return LegacyLevelEventStatus::kValidated;
}

}  // namespace detail

[[nodiscard]] inline LegacyLevelEventStatus InspectP2225LegacyLevelEventGeneric(
    std::string_view body) {
  // The local inspection budget depends on the event's validated ID.
  constexpr std::size_t kSleepingPlayersBodyBudget = 1024;
  constexpr std::size_t kBlockExplosionBodyBudget = 1024 * 1024;
  detail::PacketCursor cursor(body);
  const auto event_id = cursor.signed32();
  if (!cursor.valid()) return LegacyLevelEventStatus::kMalformed;
  switch (event_id) {
    case 9801:
      if (body.size() > kSleepingPlayersBodyBudget) return LegacyLevelEventStatus::kTooLarge;
      return detail::InspectLegacySleepingPlayers(cursor);
    case 2026:
      if (body.size() > kBlockExplosionBodyBudget) return LegacyLevelEventStatus::kTooLarge;
      return detail::InspectLegacyBlockExplosion(cursor);
    default:
      return LegacyLevelEventStatus::kUnsupported;
  }
}

}  // namespace magicstar::packet_adapters
