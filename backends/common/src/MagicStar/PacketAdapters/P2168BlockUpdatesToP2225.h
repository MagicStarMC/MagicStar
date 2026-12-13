#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2168BlockProjectionToP2225.h"
#include "MagicStar/PacketAdapters/P2225BlockUpdateConversion.h"

namespace magicstar::packet_adapters {
namespace detail {

struct P2168ToP2225BlockUpdateTarget {
  static std::optional<std::uint32_t> Project(std::uint32_t source_id) {
    return ProjectP2168TerrainBlockToP2225(source_id);
  }
};

}  // namespace detail

// Block updates use the same outbound display states as chunk palettes.
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2168BlockUpdateToP2225(
    std::uint32_t packet_id, std::string_view body, std::string& output) {
  return detail::ConvertBlockUpdate<detail::P2168ToP2225BlockUpdateTarget>(
      packet_id, body, output);
}

}  // namespace magicstar::packet_adapters
