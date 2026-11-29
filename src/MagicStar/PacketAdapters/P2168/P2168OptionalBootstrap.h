#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_OPTIONAL_BOOTSTRAP_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_OPTIONAL_BOOTSTRAP_H_

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters {

enum class P2168OptionalBootstrapStatus {
  kOmitted,
  kValidated,
  kMalformed,
  kUnsupported,
  kTooLarge,
};

// A local inspection policy, independent of either protocol's wire limits.
inline constexpr std::size_t kP2168OptionalBootstrapBodyBudget = 65536;

// Inspect a body without its packet header. This recognizer neither records
// client capabilities nor answers registration or changes required-mod checks.
[[nodiscard]] inline P2168OptionalBootstrapStatus
InspectP2168RuntimeRegistration(std::string_view body) {
  using Status = P2168OptionalBootstrapStatus;
  if (body.size() > kP2168OptionalBootstrapBodyBudget) {
    return Status::kTooLarge;
  }
  if (body.size() < 8) {
    return Status::kMalformed;
  }
  std::uint64_t runtime_id = 0;
  for (unsigned index = 0; index < 8; ++index) {
    runtime_id |=
        static_cast<std::uint64_t>(static_cast<std::uint8_t>(body[index]))
        << (index * 8);
  }
  // FNV-1a-64 of LeviLamina's optional "levilamina:register" packet ID.
  if (runtime_id != UINT64_C(0xbf7bd08f9f419cda)) {
    return Status::kUnsupported;
  }
  if (body.size() < 9) {
    return Status::kMalformed;
  }
  const auto registered = static_cast<std::uint8_t>(body[8]);
  if (registered > 1) {
    return Status::kMalformed;
  }
  std::size_t offset = 9;
  const auto count = wire::readVarUInt<std::uint64_t>(body, offset);
  if (!count) {
    return Status::kMalformed;
  }
  const auto remaining = body.size() - offset;
  if (remaining % 8 != 0 || *count != remaining / 8) {
    return Status::kMalformed;
  }
  // Unregistration is a distinct operation and is not an omission candidate.
  return registered == 1 ? Status::kOmitted : Status::kUnsupported;
}

[[nodiscard]] inline P2168OptionalBootstrapStatus InspectP2168EmptyCameraSpline(
    std::string_view body) {
  using Status = P2168OptionalBootstrapStatus;
  if (body.size() > kP2168OptionalBootstrapBodyBudget) {
    return Status::kTooLarge;
  }
  std::size_t offset = 0;
  const auto count = wire::readVarUInt<std::uint32_t>(body, offset);
  if (!count) {
    return Status::kMalformed;
  }
  // Nonempty nested formats differ. Unsupported does not promise complete
  // consumption and must not authorize passthrough.
  if (*count != 0) {
    return Status::kUnsupported;
  }
  return offset == body.size() ? Status::kValidated : Status::kMalformed;
}

namespace detail {

[[nodiscard]] inline P2168OptionalBootstrapStatus InspectFurnaceOptionsBody(
    std::string_view body) {
  using Status = P2168OptionalBootstrapStatus;
  if (body.size() > kP2168OptionalBootstrapBodyBudget) {
    return Status::kTooLarge;
  }
  if (body.empty()) {
    return Status::kMalformed;
  }
  const auto furnace_type = static_cast<std::uint8_t>(body[0]);
  std::size_t offset = 1;
  const auto left_tab = wire::readVarUInt<std::uint32_t>(body, offset);
  if (!left_tab || offset == body.size()) {
    return Status::kMalformed;
  }
  const auto filtering = static_cast<std::uint8_t>(body[offset++]);
  const auto layout = wire::readVarUInt<std::uint32_t>(body, offset);
  if (!layout || filtering > 1 || offset != body.size()) {
    return Status::kMalformed;
  }
  if (furnace_type > 3 || (*left_tab & 1U) != 0 || *left_tab > 10 ||
      (*layout & 1U) != 0 || *layout > 4) {
    return Status::kUnsupported;
  }
  return Status::kValidated;
}

}  // namespace detail

[[nodiscard]] inline P2168OptionalBootstrapStatus InspectP2168FurnaceOptions(
    std::string_view body) {
  using Status = P2168OptionalBootstrapStatus;
  const auto status = detail::InspectFurnaceOptionsBody(body);
  // 2168 predates 351. Only the verified optional notification can be omitted.
  return status == Status::kValidated ? Status::kOmitted : status;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_OPTIONAL_BOOTSTRAP_H_
