#ifndef MAGICSTAR_PACKET_ADAPTERS_P975_RESOURCE_PACKS_H_
#define MAGICSTAR_PACKET_ADAPTERS_P975_RESOURCE_PACKS_H_

#include "MagicStar/PacketAdapters/P2225/P2225ResourcePacks.h"
#include "MagicStar/PacketAdapters/P2168/P2168ResourcePacks.h"

namespace magicstar::packet_adapters {

// The fixed Cloudburst v975/v1001 inherit the same resource serializers.
inline constexpr auto ConvertP2225ResourcePacksInfoToP975 =
    convertP2225ResourcePacksInfoToP1001;
inline constexpr auto ConvertP2225ResourcePackStackToP975 =
    ConvertP2225ResourcePackStackToP2168;
inline constexpr auto ConvertP2225ResourcePackDataInfoToP975 =
    ConvertP2225ResourcePackDataInfoToP2168;
inline constexpr auto ConvertP2225ResourcePackChunkDataToP975 =
    ConvertP2225ResourcePackChunkDataToP2168;
inline constexpr auto ConvertP975ResourcePackResponseFrameToP2225 =
    convertP1001ResourcePackResponseToP2225;
inline constexpr auto ConvertP975ResourcePackChunkRequestFrameToP2225 =
    ConvertP2168ResourcePackChunkRequestFrameToP2225;

} // namespace magicstar::packet_adapters
#endif // MAGICSTAR_PACKET_ADAPTERS_P975_RESOURCE_PACKS_H_
