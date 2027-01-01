#pragma once

#include <memory>
#include <string>
class BatchedNetworkPeer;
class Level;
class NetworkIdentifier;
class NetworkSystem;

namespace ll::mod { class NativeMod; }
namespace magicstar { struct CompatibilityPolicy; }
namespace magicstar::lab {
#ifdef MAGICSTAR_LEGACY_DISCOVERY
struct NetherNetBinding;
void arm(ll::mod::NativeMod&, const CompatibilityPolicy&, const NetherNetBinding&, unsigned short port) noexcept;
#else
void arm(const std::string& bindAddress) noexcept;
#endif
void seal() noexcept;
bool ownsListener() noexcept;
bool hasActiveListener() noexcept;
void publishServerStatus(Level& level) noexcept;
enum class Disconnect { Stock, Handled, Retry };
Disconnect interceptDisconnect(NetworkSystem&, NetworkIdentifier const&, std::shared_ptr<BatchedNetworkPeer> const&) noexcept;
}
