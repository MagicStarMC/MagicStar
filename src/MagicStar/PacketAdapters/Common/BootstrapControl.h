#ifndef MAGICSTAR_PACKET_ADAPTERS_BOOTSTRAP_CONTROL_H_
#define MAGICSTAR_PACKET_ADAPTERS_BOOTSTRAP_CONTROL_H_

#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters {

enum class BootstrapControlStatus {
  kValidated,
  kMalformed,
  kUnsupported,
  kTooLarge
};

// This is a local inspection budget, not a protocol limit.
inline constexpr std::size_t kBootstrapControlFrameBudget = 64 * 1024;

struct BootstrapRespawn {
  std::uint8_t state;
  std::uint64_t player_runtime_id;
};

[[nodiscard]] inline std::optional<BootstrapRespawn> ReadBootstrapRespawn(
    std::string_view body) {
  if (body.size() < 14) return std::nullopt;
  for (std::size_t offset = 0; offset < 12; offset += 4) {
    if ((wire::little32(body.substr(offset, 4)) & 0x7f800000U) == 0x7f800000U)
      return std::nullopt;
  }
  std::size_t offset = 13;
  auto runtime_id = wire::readVarUInt<std::uint64_t>(body, offset);
  if (!runtime_id || offset != body.size()) return std::nullopt;
  return BootstrapRespawn{static_cast<std::uint8_t>(body[12]), *runtime_id};
}

struct BootstrapControlFrame {
  std::uint32_t header = 0;
  std::uint32_t packet_id = 0;
  std::optional<std::uint64_t> player_runtime_id;
  std::optional<std::int32_t> loading_screen_type;
  std::optional<std::uint32_t> loading_screen_id;
};

namespace detail {

[[nodiscard]] inline BootstrapControlStatus InspectBootstrapControlBody(
    std::uint32_t header, std::string_view frame, BootstrapControlFrame& output) {
  using Status = BootstrapControlStatus;
  std::size_t offset = 0;
  BootstrapControlFrame parsed;
  parsed.header = header;
  parsed.packet_id = header & 0x3ffU;
  bool supported = true;
  switch (parsed.packet_id) {
    case 4:
      break;
    case 33: {
      if (offset == frame.size()) {
        return Status::kMalformed;
      }
      const auto action = static_cast<std::uint8_t>(frame[offset++]);
      const auto target = wire::readVarUInt<std::uint64_t>(frame, offset);
      if (!target || offset == frame.size()) {
        return Status::kMalformed;
      }
      // Only OpenInventory names the sender. A mount, hovered actor or NPC
      // can legitimately name a different entity.
      if (action == 6) parsed.player_runtime_id = *target;
      const auto present = static_cast<std::uint8_t>(frame[offset++]);
      if (present > 1) {
        return Status::kMalformed;
      }
      if (present == 1) {
        if (frame.size() - offset < 12) {
          return Status::kMalformed;
        }
        for (unsigned axis = 0; axis < 3; ++axis) {
          const auto bits = wire::little32(frame.substr(offset, 4));
          offset += 4;
          if ((bits & 0x7f800000U) == 0x7f800000U) {
            return Status::kMalformed;
          }
        }
      }
      supported = action >= 3 && action <= 6;
      break;
    }
    case 45: {
      const auto respawn = ReadBootstrapRespawn(frame.substr(offset));
      if (!respawn) return Status::kMalformed;
      offset = frame.size();
      parsed.player_runtime_id = respawn->player_runtime_id;
      supported = respawn->state <= 2;
      break;
    }
    case 47:
      if (frame.size() - offset != 3 ||
          static_cast<std::uint8_t>(frame[offset + 2]) > 1) {
        return Status::kMalformed;
      }
      offset += 3;
      break;
    case 69:
      if (!wire::readVarUInt<std::uint32_t>(frame, offset) ||
          frame.size() - offset != 1) {
        return Status::kMalformed;
      }
      ++offset;
      break;
    case 113:
      parsed.player_runtime_id =
          wire::readVarUInt<std::uint64_t>(frame, offset);
      if (!parsed.player_runtime_id) {
        return Status::kMalformed;
      }
      break;
    case 115:
      if (frame.size() - offset != 9 ||
          static_cast<std::uint8_t>(frame[offset + 8]) > 1) {
        return Status::kMalformed;
      }
      offset += 9;
      break;
    case 312: {
      const auto encoded_type = wire::readVarUInt<std::uint32_t>(frame, offset);
      if (!encoded_type || offset == frame.size()) {
        return Status::kMalformed;
      }
      const auto type = std::bit_cast<std::int32_t>(
          (*encoded_type >> 1) ^ (0U - (*encoded_type & 1U)));
      parsed.loading_screen_type = type;
      const auto present = static_cast<std::uint8_t>(frame[offset++]);
      if (present > 1) {
        return Status::kMalformed;
      }
      if (present == 1) {
        if (frame.size() - offset < 4) {
          return Status::kMalformed;
        }
        parsed.loading_screen_id = wire::little32(frame.substr(offset, 4));
        offset += 4;
      }
      supported = type >= 0 && type <= 2;
      break;
    }
    case 321: {
      const auto length = wire::readVarUInt<std::uint32_t>(frame, offset);
      if (!length || *length > frame.size() - offset) {
        return Status::kMalformed;
      }
      offset += *length;
      if (frame.size() - offset < 2) {
        return Status::kMalformed;
      }
      const auto action = static_cast<std::uint8_t>(frame[offset++]);
      const auto enabled = static_cast<std::uint8_t>(frame[offset++]);
      if (enabled > 1) {
        return Status::kMalformed;
      }
      supported = action <= 1;
      break;
    }
    default:
      return Status::kUnsupported;
  }
  // Syntax errors take precedence over unsupported discriminants.
  if (offset != frame.size()) {
    return Status::kMalformed;
  }
  if (!supported) {
    return Status::kUnsupported;
  }
  output = parsed;
  return Status::kValidated;
}

} // namespace detail

// Validation grants no ownership or native gameplay authority; the caller
// retains the original frame.
[[nodiscard]] inline BootstrapControlStatus InspectBootstrapControlFrame(
    std::string_view frame, BootstrapControlFrame& output) {
  if (frame.size() > kBootstrapControlFrameBudget) return BootstrapControlStatus::kTooLarge;
  std::size_t offset = 0;
  const auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
  if (!header || *header > 0x3fffU) return BootstrapControlStatus::kMalformed;
  return detail::InspectBootstrapControlBody(*header, frame.substr(offset), output);
}

[[nodiscard]] inline bool ValidatePlayerInteract(std::string_view body, std::uint64_t runtime) {
  BootstrapControlFrame control;
  if (detail::InspectBootstrapControlBody(33, body, control) != BootstrapControlStatus::kValidated)
    return false;
  return !control.player_runtime_id ||
         (runtime != 0 && (*control.player_runtime_id == 0 || *control.player_runtime_id == runtime));
}

[[nodiscard]] constexpr bool IsAnnouncedPlayerRequest(std::uint32_t id) {
  return id == 45 || id == 113 || id == 312;
}

[[nodiscard]] inline bool ValidateAnnouncedPlayerRequest(
    std::uint32_t id, std::string_view body, std::uint64_t runtime) {
  if (!runtime || !IsAnnouncedPlayerRequest(id)) return false;
  if (id == 45) {
    const auto respawn = ReadBootstrapRespawn(body);
    return respawn && respawn->state == 2 && respawn->player_runtime_id == runtime;
  }
  BootstrapControlFrame control;
  if (detail::InspectBootstrapControlBody(id, body, control) != BootstrapControlStatus::kValidated)
    return false;
  return id == 113 ? control.player_runtime_id == runtime : control.loading_screen_type.value_or(0) > 0;
}

// The 26.40 container enum has two negative sentinels and contiguous values
// through Crafter. Later container kinds cannot be represented by that client.
[[nodiscard]] constexpr bool IsP2168ContainerType(std::int8_t type) {
  return type == -9 || type == -1 || (type >= 0 && type <= 36);
}

[[nodiscard]] inline bool ValidateP2168ContainerClose(std::string_view body) {
  return body.size() == 3 &&
         IsP2168ContainerType(static_cast<std::int8_t>(body[1])) &&
         static_cast<std::uint8_t>(body[2]) <= 1;
}

[[nodiscard]] inline bool ValidateP2168InventoryOptions(std::string_view body) {
  // Each verified enum fits in one canonical ZigZag byte; nonnegative values
  // are even. The filtering flag between the tabs and layouts is a raw bool.
  if (body.size() != 5 || static_cast<std::uint8_t>(body[2]) > 1) return false;
  const auto valid_enum = [](char byte, unsigned max_value) {
    const auto encoded = static_cast<std::uint8_t>(byte);
    return (encoded & 1U) == 0 && encoded <= 2 * max_value;
  };
  return valid_enum(body[0], 6) && valid_enum(body[1], 3) &&
         valid_enum(body[3], 3) && valid_enum(body[4], 3);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_BOOTSTRAP_CONTROL_H_
