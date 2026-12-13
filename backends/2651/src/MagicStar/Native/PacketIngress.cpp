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
  const auto readForP2193Backend = [&] {
    IngressSelection<BatchedNetworkPeer> captured;
    try {
      captured = plugin.CaptureP2193BackendReceive(&peer);
    } catch (...) {
      outData.clear();
      return std::pair{Status::BrokenData, false};
    }
    Status status;
    try {
      status = (peer.*origin)(outData, timepointPtr);
    } catch (...) {
      if (captured.protocol != 2225) throw;
      outData.clear();
      return std::pair{Status::BrokenData, false};
    }
    if (status != Status::HasData) return std::pair{status, false};
    if (callback) plugin.observeIngress(&peer, outData);
    return std::pair{plugin.ReceiveP2193BackendFrame(&peer, outData, captured), true};
  };
  if (!callback) return readForP2193Backend().first;
  for (unsigned consumed = 0; consumed < 16; ++consumed) {
    const auto [status, consumedFrame] = readForP2193Backend();
    if (status != Status::NoData || !consumedFrame) return status;
  }
  return Status::NoData;
}

} // namespace magicstar
