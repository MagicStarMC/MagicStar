#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225PlayerAuthInput.h"
#include "MagicStar/PacketAdapters/P975/P975InventoryTransaction.h"
#include "MagicStar/PacketAdapters/P975/P975ItemStack.h"

namespace magicstar::packet_adapters {
struct P975PlayerAuthInputResolvers {
  P975TransactionResolvers transaction;
  P975StackRequestItemResolver stack_request;
};
[[nodiscard]] inline PlayerAuthInputConversionStatus ConvertP975PlayerAuthInputFrameToP2225(
    std::string_view frame, std::string& output,
    const P975PlayerAuthInputResolvers& resolve = {}) {
  return convertLegacyPlayerAuthInputToP2225(frame, output,
      [&](std::string_view bytes, std::size_t& consumed, std::string& nested) {
        return ConvertP975ItemInteractionPrefixToP2225(bytes, consumed, nested, resolve.transaction);
      },
      [&](std::string_view bytes, std::size_t& consumed, std::string& nested) {
        return ConvertP975SingleItemStackRequestPrefixToP2225(
            bytes, consumed, nested, resolve.stack_request);
      });
}
} // namespace magicstar::packet_adapters
