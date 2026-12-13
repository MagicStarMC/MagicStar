#pragma once

#include "MagicStar/PacketAdapters/P2168BackendBusinessDispatch.h"
#include "mc/network/Packet.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace magicstar::native {

struct P2168PreparedNativeBusinessEgress {
    std::unique_ptr<::Packet> packet;
    packet_adapters::P2168PreparedBusinessEgress delivery;
};

// Use the output only on this call's success. Acknowledge the delivery after
// successful send and a recheck of the same connection's generation.
[[nodiscard]] packet_adapters::P2168BackendBusinessStatus PrepareP2168NativeBusinessEgressForP2225(
    const ::Packet& source,
    std::string_view target_definitions,
    const packet_adapters::P2168BackendBusinessPublication& publication,
    P2168PreparedNativeBusinessEgress& output
);

[[nodiscard]] packet_adapters::P2168BackendBusinessStatus PrepareP2225NativeBusinessIngressForP2168(
    std::uint32_t id, std::string_view body, std::string& output
);

} // namespace magicstar::native
