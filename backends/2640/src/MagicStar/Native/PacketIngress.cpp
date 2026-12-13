#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkHookEntrypoints.h"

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
  using Status = NetworkPeer::DataStatus;
  const auto captured = plugin.CaptureP2168BackendReceive(&peer);
  for (unsigned consumed = 0; consumed < 16; ++consumed) {
    const auto status = (peer.*origin)(outData, timepointPtr);
    if (status != Status::HasData) return status;
    const auto routed = plugin.ReceiveP2168BackendFrame(&peer, outData, captured);
    if (routed == Status::HasData) {
      if (callback && captured.protocol == 0) plugin.observeIngress(&peer, outData);
      return routed;
    }
    outData.clear();
    if (routed == Status::BrokenData || captured.protocol == 0) return routed;
  }
  return Status::NoData;
}

} // namespace magicstar
