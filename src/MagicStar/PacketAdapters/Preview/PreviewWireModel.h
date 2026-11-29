#pragma once

#include <cstdint>

namespace magicstar::packet_adapters::preview_wire {

enum class WireModel : std::uint32_t { P2225 = 2225, P2259 = 2259 };

enum class BodyDisposition { Accepted, InvalidBody, CannotRepresent, CapacityExceeded };

struct BodyCheck {
    BodyDisposition disposition = BodyDisposition::Accepted;
    const char* diagnostic = nullptr;
    explicit operator bool() const { return disposition == BodyDisposition::Accepted; }
};

} // namespace magicstar::packet_adapters::preview_wire
