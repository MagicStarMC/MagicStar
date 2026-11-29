#pragma once

#include <array>
#include <bit>
#include <cmath>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters {

enum class AnimateConversionStatus {
  Converted,
  Malformed,
  Unsupported,
  TooLarge
};
inline constexpr std::size_t kAnimateBodyBudget = 256;

namespace detail {
[[nodiscard]] inline std::optional<std::size_t> readAnimatePrefix(
    std::string_view body) {
  if (body.empty()) {
    return std::nullopt;
  }
  auto action = static_cast<std::uint8_t>(body[0]);
  if (action != 0 && action != 1 && action != 3 && action != 4 && action != 5) {
    return std::nullopt;
  }
  std::size_t offset = 1;
  if (!wire::readVarUInt<std::uint64_t>(body, offset) ||
      body.size() - offset < 5) {
    return std::nullopt;
  }
  if (!std::isfinite(
          std::bit_cast<float>(wire::little32(body.substr(offset, 4))))) {
    return std::nullopt;
  }
  offset += 4;
  auto hasSource = static_cast<std::uint8_t>(body[offset++]);
  if (hasSource > 1) {
    return std::nullopt;
  }
  if (hasSource) {
    auto size = wire::readVarUInt<std::uint32_t>(body, offset);
    if (!size || *size > body.size() - offset) {
      return std::nullopt;
    }
    auto source = body.substr(offset, *size);
    constexpr std::array<std::string_view, 9> sources{
        "none",    "build",     "mine",     "interact", "attack",
        "useitem", "throwitem", "dropitem", "event"};
    bool known = false;
    for (auto candidate : sources) {
      known |= candidate == source;
    }
    if (!known) {
      return std::nullopt;
    }
    offset += *size;
  }
  return offset;
}
// The legacy swing has no hand selector. Preserve its main-hand semantics.
[[nodiscard]] inline AnimateConversionStatus ConvertLegacyAnimateFrameToP2225(
    std::string_view frame, std::string& output) {
  using Status = AnimateConversionStatus;
  if (frame.size() > kAnimateBodyBudget + 3) {
    return Status::TooLarge;
  }
  std::size_t headerSize = 0;
  auto header = wire::readVarUInt<std::uint32_t>(frame, headerSize);
  if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 44) {
    return Status::Malformed;
  }
  auto body = frame.substr(headerSize);
  auto end = detail::readAnimatePrefix(body);
  if (!end || *end != body.size()) {
    return Status::Malformed;
  }
  std::string converted(frame);
  converted.push_back('\0');
  output.swap(converted);
  return Status::Converted;
}
}  // namespace detail

[[nodiscard]] inline AnimateConversionStatus convertP1001AnimateFrameToP2225(
    std::string_view frame, std::string& output) {
  return detail::ConvertLegacyAnimateFrameToP2225(frame, output);
}

[[nodiscard]] inline AnimateConversionStatus convertP2225AnimateToP1001(
    std::string_view body, std::string& output) {
  using Status = AnimateConversionStatus;
  if (body.size() > kAnimateBodyBudget) {
    return Status::TooLarge;
  }
  auto end = detail::readAnimatePrefix(body);
  if (!end || body.size() - *end != 1) {
    return Status::Malformed;
  }
  auto hand = static_cast<std::uint8_t>(body[*end]);
  if (hand > 1) {
    return Status::Unsupported;
  }
  // Both native hands use the one legacy swing presentation; gameplay is
  // unchanged.
  std::string converted(body.substr(0, *end));
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
