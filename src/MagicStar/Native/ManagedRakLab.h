#pragma once

#include <memory>
class BatchedNetworkPeer;
class NetworkIdentifier;
class NetworkSystem;

namespace magicstar::lab {
void arm() noexcept;
void seal() noexcept;
bool ownsListener() noexcept;
void publishOnline(int count) noexcept;
enum class Disconnect { Stock, Handled, Retry };
Disconnect interceptDisconnect(NetworkSystem&, NetworkIdentifier const&, std::shared_ptr<BatchedNetworkPeer> const&) noexcept;
}
