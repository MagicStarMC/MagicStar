#pragma once

#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/P2168PlayerRequests.h"
#include "MagicStar/PacketAdapters/P2193ChatCommands.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ValidateP2225PlayerCommandForP2168(
    std::string_view body) {
  // The native handler resolves the authenticated player and command permissions.
  if (!ValidateP2168PlayerRequest(77, body, 0)) return false;

  detail::PacketCursor request(body);
  request.string();  // Command line.
  request.string();  // Origin type.
  request.skip(16);  // Command-instance UUID.
  request.string();  // Request ID.
  request.skip(8);   // Player unique ID.
  return !request.boolean() && request.valid();
}

[[nodiscard]] inline bool ValidateP2168PlayerCommandOutputForP2225(
    std::string_view body) {
  return body.size() <= kAvailableCommandsBodyBudget &&
         detail::ValidateP2193CommandOutput(body);
}

}  // namespace magicstar::packet_adapters
