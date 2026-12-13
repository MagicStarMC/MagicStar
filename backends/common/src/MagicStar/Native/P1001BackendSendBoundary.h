#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>

#include "MagicStar/Runtime/P1001BackendSession.h"
#include "mc/common/SubClientId.h"

class NetworkIdentifier;
class NetworkSystem;
class Packet;

namespace magicstar::native {

using P1001BlockProjection = std::function<std::optional<std::uint32_t>(std::uint32_t)>;
using P1001RecipientCurrent =
    std::function<std::unique_lock<std::mutex>(NetworkSystem&, const NetworkIdentifier&, std::uint64_t)>;
using P1001SingleSendOrigin = void (*)(NetworkSystem&, const NetworkIdentifier&, const Packet&, SubClientId);

// The caller keeps the session and recipient alive and checks the selected
// peer before native send and again under the ingress ledger lock for confirmation.
// Converted records a native send return for the current generation.
// A routed packet has no canonical fallback, including on Rejected.
[[nodiscard]] packet_adapters::P1001BackendDispatchStatus SendP1001BackendPacket(
    P1001BackendSession& session,
    std::uint64_t generation,
    NetworkSystem& network,
    const NetworkIdentifier& recipient,
    const Packet& source,
    SubClientId recipient_sub_id,
    const packet_adapters::P1001ReferenceWorldAssets& assets,
    const P1001BlockProjection& project_block,
    const P1001RecipientCurrent& lock_current,
    P1001SingleSendOrigin original_send);

}  // namespace magicstar::native
