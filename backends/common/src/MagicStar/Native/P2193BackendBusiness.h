#pragma once

#include "MagicStar/PacketAdapters/P2193BackendBusinessDispatch.h"
#include "mc/network/Packet.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace magicstar::native {

struct P2193PreparedNativeBusinessEgress {
  std::unique_ptr<::Packet> packet;
  packet_adapters::P2193PreparedBusinessEgress delivery;
};

// Serialize operations for each consumer. Use the output only on this call's
// success and acknowledge the delivery only after a successful send to the
// same consumer and a recheck of its connection generation.
[[nodiscard]] packet_adapters::P2193BackendBusinessStatus PrepareP2193NativeBusinessEgressForP2225(
    const ::Packet& source, const packet_adapters::P2193BackendBusinessPublication& publication,
    P2193PreparedNativeBusinessEgress& output);

// World lookups must run on the level thread using the caller's current player binding.
[[nodiscard]] packet_adapters::P2193BackendBusinessStatus PrepareP2225NativeBusinessIngressForP2193(
    std::uint32_t id, std::string_view body, const packet_adapters::P2193BackendBusinessPublication& publication,
    std::uint64_t bound_player_runtime_id, std::string& output);

}  // namespace magicstar::native
