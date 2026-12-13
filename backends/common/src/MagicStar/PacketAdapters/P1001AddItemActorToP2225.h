#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P1001ActorForP2225.h"
#include "MagicStar/PacketAdapters/P1001InventoryToP2225.h"

namespace magicstar::packet_adapters {
namespace p1001_backend {
inline constexpr std::uint32_t kAddItemActor = 15;
inline constexpr std::uint32_t kTakeItemActor = 17;
}  // namespace p1001_backend

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP1001AddItemActorToP2225(
    std::string_view body, std::string& output, const P1001ToP2225ItemBinding& binding,
    const P1001ExactBlockProjection* exact_blocks = nullptr) {
  using namespace detail;
  using Status = P2225InventoryConversionStatus;
  using ActorStatus = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;

  PacketCursor identifiers(body);
  identifiers.signed64();  // The unique ID uses the signed wire form.
  const auto runtime_id = identifiers.var64();
  if (!identifiers.valid() || runtime_id == 0) return Status::Malformed;
  const auto item_offset = identifiers.offset();

  P2225InventoryWriter target;
  target.append(body.substr(0, item_offset));
  P2225InventoryCursor item(body.substr(item_offset));
  const auto item_id = item.signed32();
  const auto item_status = AppendP1001LegacyActorItemForP2225(item_id, item, target, binding, exact_blocks);
  if (item_status != Status::Converted) return item_status;

  const auto tail = body.substr(item_offset + item.offset());
  PacketCursor cursor(tail);
  for (unsigned scalar = 0; scalar < 6; ++scalar) cursor.finiteFloat();
  if (!cursor.valid()) return Status::Malformed;
  P1001ActorMetadataSelectors selectors;
  const auto metadata_status = ReadP1001ActorMetadataSelectors(cursor, "minecraft:item", selectors);
  if (metadata_status == ActorStatus::Unsupported) return Status::Unsupported;
  if (metadata_status != ActorStatus::Converted) return Status::Malformed;
  cursor.boolean();  // Both layouts end at FromFishing.
  if (!cursor.finished()) return Status::Malformed;
  if (item_id == 0 || selectors.unbound) return Status::Unsupported;

  std::string projected_tail;
  if (WriteP1001ActorForP2225(tail, selectors, {}, projected_tail) != ActorStatus::Converted)
    return Status::TooLarge;
  target.append(projected_tail);
  return target.finish(output);
}

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP1001TakeItemActorToP2225(
    std::string_view body, std::string& output) {
  using Status = P2225ActorDataConversionStatus;
  constexpr std::size_t kBodyBudget = 2 * 10;  // Two VarUInt64s.
  if (body.size() > kBodyBudget) return Status::TooLarge;
  detail::PacketCursor cursor(body);
  const auto item_id = cursor.var64();
  const auto taker_id = cursor.var64();
  if (item_id == 0 || taker_id == 0 || !cursor.finished()) return Status::Malformed;
  output.assign(body);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
