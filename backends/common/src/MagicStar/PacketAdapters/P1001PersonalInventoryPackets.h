#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/P2225Inventory.h"

namespace magicstar::packet_adapters {
namespace p1001_backend {
inline constexpr std::uint32_t kInteract = 33;
inline constexpr std::uint32_t kContainerOpen = 46;
inline constexpr std::uint32_t kContainerClose = 47;
}  // namespace p1001_backend

enum class P1001ContainerType : std::uint8_t { Chest = 0, Workbench = 1, None = 0xf7, Personal = 0xff };

[[nodiscard]] constexpr bool IsP1001WorldContainer(P1001ContainerType type) {
  return type == P1001ContainerType::Chest || type == P1001ContainerType::Workbench;
}

struct P1001ContainerOpening {
  std::uint8_t window;
  P1001ContainerType type;
  std::array<std::int32_t, 3> coordinates;
};

struct P1001ContainerClosing {
  std::uint8_t window;
  P1001ContainerType type;
  bool server_initiated;
};

namespace detail {

[[nodiscard]] constexpr bool IsP1001AllocatedWindow(std::uint8_t window) {
  return window >= 1 && window <= 100;
}

[[nodiscard]] inline std::optional<P1001ContainerClosing> ReadP1001ContainerClose(
    std::string_view body) {
  PacketCursor cursor(body);
  const auto window = cursor.byte();
  const auto type = static_cast<P1001ContainerType>(cursor.byte());
  const auto server_initiated = cursor.boolean();
  if (!cursor.finished()) return std::nullopt;
  return P1001ContainerClosing{window, type, server_initiated};
}
}  // namespace detail

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225OpenInventoryInteractToP1001(
    std::string_view body, std::uint64_t self_runtime_id, std::string& output) {
  using Status = P2225InventoryConversionStatus;
  constexpr std::uint8_t kOpenInventory = 6;
  detail::PacketCursor cursor(body);
  const auto action = cursor.byte();
  const auto target = cursor.var64();
  const auto has_position = cursor.boolean();
  if (has_position) {
    for (unsigned axis = 0; axis < 3; ++axis) cursor.finiteFloat();
  }
  if (!cursor.finished()) return Status::Malformed;
  if (action != kOpenInventory || has_position || self_runtime_id == 0 ||
      (target != 0 && target != self_runtime_id)) {
    return Status::Unsupported;
  }

  // An omitted target must still reach the native handler as this player.
  std::string converted(1, static_cast<char>(kOpenInventory));
  binary::appendVarUInt(converted, self_runtime_id);
  converted.push_back('\0');
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline P2225InventoryConversionStatus ReadP1001ContainerOpenForP2225(
    std::string_view body, P1001ContainerOpening& opening) {
  using Status = P2225InventoryConversionStatus;
  detail::PacketCursor cursor(body);
  const auto window = cursor.byte();
  const auto type = static_cast<P1001ContainerType>(cursor.byte());
  const std::array coordinates{cursor.signed32(), cursor.signed32(), cursor.signed32()};
  const auto entity = cursor.signed64();
  if (!cursor.finished()) return Status::Malformed;
  if (!detail::IsP1001AllocatedWindow(window) ||
      (type != P1001ContainerType::Personal && (!IsP1001WorldContainer(type) || entity != -1))) {
    return Status::Unsupported;
  }
  opening = {window, type, coordinates};
  return Status::Converted;
}

[[nodiscard]] inline P2225InventoryConversionStatus ReadP2225ContainerCloseForP1001(
    std::string_view body, P1001ContainerClosing& closing) {
  using Status = P2225InventoryConversionStatus;
  const auto close = detail::ReadP1001ContainerClose(body);
  if (!close) return Status::Malformed;
  if (!detail::IsP1001AllocatedWindow(close->window) || close->server_initiated ||
      (close->type != P1001ContainerType::Personal && !IsP1001WorldContainer(close->type))) {
    return Status::Unsupported;
  }
  closing = *close;
  return Status::Converted;
}

[[nodiscard]] inline P2225InventoryConversionStatus ReadP1001ContainerCloseForP2225(
    std::string_view body, P1001ContainerClosing& closing) {
  using Status = P2225InventoryConversionStatus;
  const auto close = detail::ReadP1001ContainerClose(body);
  if (!close) return Status::Malformed;
  if (!detail::IsP1001AllocatedWindow(close->window) ||
      (close->type != P1001ContainerType::None &&
       (!IsP1001WorldContainer(close->type) || !close->server_initiated))) {
    return Status::Unsupported;
  }
  closing = *close;
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
