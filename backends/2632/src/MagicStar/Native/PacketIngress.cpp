#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkHookEntrypoints.h"

#    include "MagicStar/Native/P1001BackendTransport.h"

#include <utility>

namespace magicstar {

NetworkPeer::DataStatus native::receiveIngress(
    BatchedNetworkPeer& peer,
    std::string& outData,
    std::shared_ptr<std::chrono::steady_clock::time_point> const& timepointPtr,
    IngressReceiveOrigin const& origin
) {
  auto& plugin = MagicStar::getInstance();
  auto callback = plugin.enterNativeCallback();
  return receiveP1001Backend(plugin, peer, outData, timepointPtr, origin, callback);
}

} // namespace magicstar
