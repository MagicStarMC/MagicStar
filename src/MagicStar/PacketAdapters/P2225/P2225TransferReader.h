#pragma once

#include <optional>

#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

namespace magicstar::packet_adapters::detail {

[[nodiscard]] inline std::optional<bool> ReadP2225TransferFields(P2225InventoryCursor& cursor) {
  cursor.slice();  // Server address.
  cursor.take(2);  // Port.
  cursor.boolean();  // Reload world.
  const bool gathering = cursor.boolean();
  if (gathering) {
    cursor.take(16);  // Experience UUID.
    cursor.slice();  // Experience name.
    if (cursor.boolean()) cursor.take(16);  // World UUID.
    if (cursor.boolean()) cursor.slice();  // World name.
    cursor.slice();  // Creator ID.
    if (cursor.boolean()) cursor.take(16);  // Target UUID.
    if (cursor.boolean()) cursor.slice();  // Scenario ID.
    if (cursor.boolean()) cursor.slice();  // Server ID.
  }
  if (!cursor.valid()) return std::nullopt;
  return gathering;
}

}  // namespace magicstar::packet_adapters::detail
