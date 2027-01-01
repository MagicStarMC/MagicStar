#pragma once
#include "ll/api/mod/NativeMod.h"
#include <string_view>
class BatchedNetworkPeer;
class NetworkIdentifier;
namespace magicstar::native { struct RuntimeConfig; }
namespace magicstar::host::nether {
void start(ll::mod::NativeMod &, native::RuntimeConfig const &);
void stop();
bool ownsLoopback(NetworkIdentifier const &);
bool admit(BatchedNetworkPeer *, std::string_view, bool);
} // namespace magicstar::host::nether
