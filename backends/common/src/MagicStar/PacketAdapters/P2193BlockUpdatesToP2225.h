#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2193BlockProjectionToP2225.h"
#include "MagicStar/PacketAdapters/P2225BlockUpdateConversion.h"

namespace magicstar::packet_adapters {
namespace detail {

struct P2193ToP2225BlockUpdateTarget {
  static std::optional<std::uint32_t> Project(std::uint32_t source) {
    return ProjectP2193TerrainBlockToP2225(source);
  }
};

}  // namespace detail

// Incremental terrain shares the display projection used by the chunk palettes.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2193BlockUpdateToP2225(
    std::uint32_t id, std::string_view body, std::string& output) {
  return detail::ConvertBlockUpdate<detail::P2193ToP2225BlockUpdateTarget>(
      id, body, output);
}

}  // namespace magicstar::packet_adapters
