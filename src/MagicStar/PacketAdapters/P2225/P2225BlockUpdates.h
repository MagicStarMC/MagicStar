#ifndef MAGICSTAR_PACKETADAPTERS_LEGACY_P2225_BLOCK_UPDATES_H_
#define MAGICSTAR_PACKETADAPTERS_LEGACY_P2225_BLOCK_UPDATES_H_

#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P2225/P2225BlockUpdateConversion.h"

namespace magicstar::packet_adapters {
[[nodiscard]] inline P2225ChunkConversionStatus convertP2225BlockUpdateToP1001(
    std::uint32_t packetId, std::string_view body, std::string& output) {
  return ConvertP2225BlockUpdateToP1001(packetId, body, output);
}
}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKETADAPTERS_LEGACY_P2225_BLOCK_UPDATES_H_
