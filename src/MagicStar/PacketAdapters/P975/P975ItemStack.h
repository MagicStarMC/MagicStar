#pragma once

#include "MagicStar/PacketAdapters/P1001/P1001ItemStackRequest.h"
#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"
#include "MagicStar/PacketAdapters/P975/P975BlockProjection.h"

namespace magicstar::packet_adapters {
using P975StackRequestItemResolver = P1001StackRequestItemResolver;
using P975ItemStackRequestDiagnostics = P1001ItemStackRequestDiagnostics;

[[nodiscard]] inline ItemStackRequestConversionStatus ConvertP975SingleItemStackRequestPrefixToP2225(
    std::string_view bytes, std::size_t& consumed, std::string& output,
    const P975StackRequestItemResolver& resolve = {}) {
  return convertP1001SingleItemStackRequestPrefixToP2225(
      bytes, consumed, output, resolve, ProjectP2225BlockNetworkIdToP975);
}

[[nodiscard]] inline ItemStackRequestConversionStatus ConvertP975ItemStackRequestBodyToP2225(
    std::string_view body, std::string& output, const P975StackRequestItemResolver& resolve = {},
    P975ItemStackRequestDiagnostics* diagnostics = nullptr) {
  return convertP1001ItemStackRequestBodyToP2225(
      body, output, diagnostics, resolve, ProjectP2225BlockNetworkIdToP975);
}

[[nodiscard]] inline ItemStackRequestConversionStatus ConvertP975ItemStackRequestFrameToP2225(
    std::string_view frame, std::string& output, const P975StackRequestItemResolver& resolve = {},
    P975ItemStackRequestDiagnostics* diagnostics = nullptr) {
  return convertP1001ItemStackRequestFrameToP2225(
      frame, output, diagnostics, resolve, ProjectP2225BlockNetworkIdToP975);
}

// The 975 and 1001 response schemas have the same container, slot and name fields.
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225ItemStackResponseBodyToP975(
    std::string_view body, std::string& output) {
  return convertP2225ItemStackResponseToP1001(body, output);
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225ItemStackResponseFrameToP975(
    std::string_view frame, std::string& output) {
  using Status = P2225InventoryConversionStatus;
  if (frame.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  std::size_t offset = 0;
  auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
  if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 148) return Status::Malformed;
  std::string body;
  auto status = ConvertP2225ItemStackResponseBodyToP975(frame.substr(offset), body);
  if (status != Status::Converted) return status;
  std::string converted(frame.substr(0, offset));
  converted.append(body);
  if (converted.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}
} // namespace magicstar::packet_adapters
