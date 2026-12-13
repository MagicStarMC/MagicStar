#pragma once

#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include "MagicStar/Runtime/IngressConnections.h"
#include "MagicStar/Runtime/P1001BackendSession.h"

class BatchedNetworkPeer;

namespace magicstar::native {

using P1001ReceiveSelection = IngressSelection<BatchedNetworkPeer>;
using P1001ReceiveCurrent = std::function<std::unique_lock<std::mutex>(const P1001ReceiveSelection&)>;

// The caller only routes here after native login success. The current-peer
// guard holds the ingress ledger lock through the final session and frame commit.
[[nodiscard]] packet_adapters::P1001BackendDispatchStatus ReceiveP1001AuthenticatedBackendFrame(
    P1001BackendSession& session,
    const P1001ReceiveSelection& connection,
    std::thread::id level_thread,
    const P1001ReceiveCurrent& lock_current,
    std::string& frame,
    const packet_adapters::P1001ExactBlockProjection* exact_blocks = nullptr);

}  // namespace magicstar::native
