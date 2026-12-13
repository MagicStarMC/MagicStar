#pragma once

#include <cstddef>
#include <string_view>

#include "MagicStar/PacketAdapters/AvailableCommandsReader.h"
#include "MagicStar/PacketAdapters/P2225CommandEditors.h"

namespace magicstar::packet_adapters {

enum class P1001PlayerCommandStatus { Converted, Malformed, Unsupported, TooLarge };

namespace detail {

inline constexpr std::size_t kP1001CommandRequestBudget = 1024U * 1024U;

[[nodiscard]] inline P1001PlayerCommandStatus ValidateP2225CommandRequestForP1001(std::string_view body) {
  using Status = P1001PlayerCommandStatus;
  if (body.size() > kP1001CommandRequestBudget) return Status::TooLarge;

  PacketCursor cursor(body);
  const auto command = cursor.readString();
  const auto origin = cursor.readString();
  cursor.skip(16); // Command request UUID.
  cursor.string(); // Request ID.
  const auto player_claim = cursor.little64();
  const auto internal = cursor.boolean();
  const auto version = cursor.readString();
  if (!cursor.finished() || command.empty()) return Status::Malformed;

  // BDS supplies the command context from the initialized primary connection.
  return origin == "player" && player_claim == 0 && !internal && version == "latest"
             ? Status::Converted : Status::Unsupported;
}

[[nodiscard]] inline P1001PlayerCommandStatus ValidateP1001CommandOutputForP2225(std::string_view body) {
  using Status = P1001PlayerCommandStatus;
  if (body.size() > kAvailableCommandsBodyBudget) return Status::TooLarge;

  PacketCursor cursor(body);
  const auto origin = cursor.readString();
  if (!ReadCommandOutputAfterOrigin(cursor, [](PacketCursor&) {})) return Status::Malformed;
  return origin == "player" ? Status::Converted : Status::Unsupported;
}

}  // namespace detail
}  // namespace magicstar::packet_adapters
