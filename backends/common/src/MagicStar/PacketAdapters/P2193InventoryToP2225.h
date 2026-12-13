#pragma once

#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2193ItemToP2225.h"
#include "MagicStar/PacketAdapters/P2225InventoryContentReader.h"
#include "MagicStar/PacketAdapters/P2225InventorySlotReader.h"

namespace magicstar::packet_adapters {
namespace detail {

[[nodiscard]] inline P2193InventoryStatus AppendP2193InventoryBytesForP2225(
    std::string& output, std::string_view bytes) {
  using Status = P2193InventoryStatus;
  if (bytes.size() > kP2193InventoryBodyBudget - output.size()) return Status::TooLarge;
  output.append(bytes);
  return Status::Converted;
}

[[nodiscard]] inline P2193InventoryStatus AppendP2193InventoryItemForP2225(
    std::string& output, const P2225ItemInstanceNewView& item,
    const P2193ToP2225ItemBinding& binding) {
  const auto encoded = WriteP2225ItemInstanceNewForClient(item, binding);
  if (!encoded) return P2193InventoryStatus::Unsupported;
  return AppendP2193InventoryBytesForP2225(output, *encoded);
}

}  // namespace detail

[[nodiscard]] inline P2193InventoryStatus ConvertP2193InventoryContentToP2225(
    std::string_view body, std::string& output, const P2193ToP2225ItemBinding& binding) {
  using Status = P2193InventoryStatus;
  if (body.size() > kP2193InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  std::string converted;
  auto projection = Status::Converted;
  const auto status = detail::VisitP2225InventoryContent(
      cursor,
      [&](std::uint32_t window, std::uint32_t) {
        if (window > 255 && window < 0xffffff80U) projection = Status::Unsupported;
        else converted.assign(cursor.since(0));
        return Status::Converted;
      },
      [&](const P2225ItemInstanceNewView& item) {
        // Finish validating the body even if a parsed field has no target representation.
        if (projection == Status::Converted)
          projection = detail::AppendP2193InventoryItemForP2225(converted, item, binding);
        return Status::Converted;
      },
      [&](const P2225FullContainerNameView& container) {
        if (projection == Status::Converted) {
          if (container.name > 66) projection = Status::Unsupported;
          else projection = detail::AppendP2193InventoryBytesForP2225(converted, container.raw_bytes);
        }
        return Status::Converted;
      });
  if (status != Status::Converted) return status;
  if (!cursor.finished()) return Status::Malformed;
  if (projection != Status::Converted) return projection;
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline P2193InventoryStatus ConvertP2193InventorySlotToP2225(
    std::string_view body, std::string& output, const P2193ToP2225ItemBinding& binding) {
  using Status = P2193InventoryStatus;
  if (body.size() > kP2193InventoryBodyBudget) return Status::TooLarge;
  P2225InventorySlotView view;
  if (!ReadP2225InventorySlot(body, view)) return Status::Malformed;
  if (view.container && view.container->name > 66) return Status::Unsupported;
  std::string converted(view.header_bytes);
  for (const auto& item : view.items()) {
    const auto status = detail::AppendP2193InventoryItemForP2225(converted, item, binding);
    if (status != Status::Converted) return status;
  }
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
