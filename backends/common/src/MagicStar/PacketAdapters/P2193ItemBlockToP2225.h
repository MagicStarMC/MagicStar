#pragma once

#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P2193BlockProjectionToP2225.h"

namespace magicstar::packet_adapters::detail {

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2193ItemBlockToP2225(
    std::int32_t source_item_id, std::int16_t target_item_id, std::uint32_t aux,
    std::uint32_t source_block_id) {
  if (source_block_id == 0) return 0;

  // The native 2225 CreativeContent capture binds chorus_plant aux 0 to the
  // state with all six connections clear. JSPrismarine v2225 wire/0x91.bin
  // is pinned at commit 52e602487e73841c698e18fa129be7aa402db74c.
  constexpr std::int32_t chorus_plant_item_id = 240;
  if (source_item_id == chorus_plant_item_id && target_item_id == chorus_plant_item_id &&
      aux == 0 && source_block_id == 0xa356ee0dU) {
    return 0x244b8ba6U;
  }
  return ProjectP2193ExactBlockNetworkIdToP2225(source_block_id);
}

}  // namespace magicstar::packet_adapters::detail
