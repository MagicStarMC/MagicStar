#ifndef MAGICSTAR_PACKET_ADAPTERS_ITEM_IDENTITY_H_
#define MAGICSTAR_PACKET_ADAPTERS_ITEM_IDENTITY_H_

#include <cstdint>
#include <string>

namespace magicstar::packet_adapters {
struct ItemIdentity {
  std::string identifier;
  // Retained spelling keeps existing resolver signatures and callers
  // compatible.
  std::uint32_t blockNetworkId = 0;
};
}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_ITEM_IDENTITY_H_
