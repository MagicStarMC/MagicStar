#ifndef MAGICSTAR_PACKET_ADAPTERS_P2193_GAMEPLAY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2193_GAMEPLAY_H_

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P2225/P2225PlayerAuthInput.h"
#include "MagicStar/PacketAdapters/P2168/P2168NativeBootstrap.h"
#include "MagicStar/PacketAdapters/P2168/P2168StackRequest.h"
#include "MagicStar/PacketAdapters/P2193/P2193Inventory.h"
#include "MagicStar/PacketAdapters/P2225/P2225InventoryTransactionReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225StackResponseReader.h"

namespace magicstar::packet_adapters {

struct P2193InteractionAccess {
  const P2193ItemBinding& binding;
  P2193NumericItemResolver item;
  std::function<std::optional<std::uint32_t>(const std::array<std::int32_t, 3>&)> block;
  P2168NamedItemResolver named = nullptr;
};

namespace detail {

using P2193StackRequestReader =
    StackRequestToP2225Reader<P2193ItemBinding, ProjectP2225BlockNetworkIdToP2193>;

inline P2193InventoryStatus P2193StackRequestFailure(P2168StackRequestStatus status) {
  if (status == P2168StackRequestStatus::Unsupported) return P2193InventoryStatus::Unsupported;
  if (status == P2168StackRequestStatus::TooLarge) return P2193InventoryStatus::TooLarge;
  return P2193InventoryStatus::Malformed;
}

inline P2193InventoryStatus AppendP2193TransactionActions(
    P2225InventoryCursor& cursor, std::string& converted,
    const P2193InteractionAccess& access) {
  using Status = P2193InventoryStatus;
  auto start = cursor.offset();
  const auto count = cursor.var32();
  if (count > 512) return Status::TooLarge;
  if (!cursor.countFits(count, 20)) return Status::Malformed;
  converted.append(cursor.since(start));
  for (std::uint32_t index = 0; index < count; ++index) {
    start = cursor.offset();
    P2225TransactionActionView action;
    if (!ReadTransactionAction(cursor, action)) return Status::Malformed;
    if ((action.source != 0 && action.source != 2 && action.source != 3 &&
         action.source != 99999) ||
        action.has_window != (action.source == 0 || action.source == 99999) ||
        action.has_flags != (action.source == 2))
      return Status::Unsupported;
    const auto old_item = WriteP2225ItemInstanceNewFromP2193(
        action.old_item, access.binding, access.item);
    const auto new_item = WriteP2225ItemInstanceNewFromP2193(
        action.new_item, access.binding, access.item);
    if (!old_item || !new_item) return Status::Unsupported;
    const auto prefix_size = action.old_item.raw_bytes.size() + action.new_item.raw_bytes.size();
    converted.append(cursor.since(start).substr(0, cursor.offset() - start - prefix_size));
    converted.append(*old_item);
    converted.append(*new_item);
  }
  return Status::Converted;
}

inline P2193InventoryStatus AppendP2193TransactionUse(
    P2225InventoryCursor& cursor, std::string& converted, std::uint32_t variant,
    const P2193InteractionAccess& access) {
  using Status = P2193InventoryStatus;
  P2225TransactionUseView use;
  if (!ReadTransactionUsePrefix(cursor, variant, use)) return Status::Malformed;
  if (variant == 2) use.hand = cursor.byte();
  if (!ReadTransactionItemAndVectors(cursor, variant, use)) return Status::Malformed;
  if (variant == 2 && !ReadTransactionUsePrediction(cursor, use)) return Status::Malformed;
  const bool hasFace = use.face <= 5 || use.face == 255;
  if (!use.hasValidSlot() || use.action < 0 ||
      use.action > (variant == 2 ? 3 : 1) ||
      (variant == 2 && (use.hand > 1 || use.trigger > 2 || (use.action != 1 && !hasFace))) ||
      (variant == 3 && !use.runtime_nonzero))
    return Status::Unsupported;
  const auto item = WriteP2225ItemInstanceNewFromP2193(use.item, access.binding, access.item);
  if (!item) return Status::Unsupported;
  const auto prefixOffset = converted.size();
  converted.append(use.prefix_bytes);
  if (variant == 2 && use.action == 1 && !hasFace)
    converted[prefixOffset + use.face_offset] = static_cast<char>(255);
  if (variant != 4) converted.push_back(static_cast<char>(use.hand));
  converted.append(*item);
  converted.append(use.vector_bytes);
  if (variant == 4) converted.push_back(0);
  if (variant == 2) {
    auto block = std::optional<std::uint32_t>{0};
    if (use.action != 1) {
      block = ResolveInteractionBlockNetworkId<
          ProjectP2225TerrainBlockToP2193, ProjectP2225BlockNetworkIdToP2193>(
              use.block, access.block ? access.block(use.coordinates) : std::nullopt);
      if (!block) return Status::Unsupported;
    }
    wire::appendVarUInt32(converted, *block);
    converted.append(use.prediction_bytes);
  }
  return Status::Converted;
}

inline P2193InventoryStatus AppendP2193ItemInteraction(
    P2225InventoryCursor& cursor, std::string& converted,
    const P2193InteractionAccess& access) {
  using Status = P2193InventoryStatus;
  P2225TransactionHeaderView legacy;
  if (!ReadTransactionLegacySlots(cursor, legacy)) return Status::Malformed;
  converted.append(legacy.request_bytes);
  const auto actions = AppendP2193TransactionActions(cursor, converted, access);
  if (actions != Status::Converted) return actions;
  return AppendP2193TransactionUse(cursor, converted, 2, access);
}
}  // namespace detail

[[nodiscard]] inline P2193InventoryStatus ConvertP2193TransactionToP2225(
    std::string_view body, std::string& output, const P2193InteractionAccess& access) {
  using Status = P2193InventoryStatus;
  if (body.size() > kP2193EquipmentBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2225TransactionHeaderView legacy;
  if (!detail::ReadTransactionLegacySlots(cursor, legacy)) return Status::Malformed;
  const auto variant = cursor.var32();
  if (!cursor.valid() || variant > 4) return Status::Malformed;
  std::string converted(cursor.since(0));
  auto status = detail::AppendP2193TransactionActions(cursor, converted, access);
  if (status != Status::Converted) return status;
  if (variant >= 2) {
    status = detail::AppendP2193TransactionUse(cursor, converted, variant, access);
    if (status != Status::Converted) return status;
  }
  if (!cursor.finished()) return Status::Malformed;
  if (converted.size() > kP2193EquipmentBodyBudget) return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline P2193InventoryStatus ConvertP2193GameplayInputToP2225(
    std::string_view body, std::string& output, const P2193InteractionAccess& access,
    InventoryRequestObservation* observation = nullptr) {
  using Status = P2193InventoryStatus;
  if (body.size() > kPlayerAuthInputFrameBudget) return Status::TooLarge;
  detail::PlayerAuthInputCursor cursor(body);
  const auto layout = detail::readP2225PlayerAuthInputPrefix(cursor);
  if (!layout) return Status::Malformed;
  if (!detail::isP2225ClientMode(layout->inputMode, layout->playMode, layout->interactionModel))
    return Status::Unsupported;
  const auto interaction = cursor.presence();
  if (!interaction) return Status::Malformed;
  std::string converted(body.substr(0, cursor.offset()));
  if (*interaction) {
    if (!layout->flags[34]) return Status::Unsupported;
    const auto remaining = body.substr(cursor.offset());
    detail::P2225InventoryCursor item(remaining.substr(0, kP2193EquipmentBodyBudget));
    const auto status = detail::AppendP2193ItemInteraction(item, converted, access);
    if (status != Status::Converted) return status;
    if (!cursor.advance(item.offset())) return Status::Malformed;
  }
  const auto stack = cursor.presence();
  if (!stack) return Status::Malformed;
  converted.push_back(*stack ? 1 : 0);
  if (*stack) {
    if (!layout->flags[36]) return Status::Unsupported;
    detail::P2193StackRequestReader request(
        body.substr(cursor.offset(), kP2168StackRequestBodyLimit), &access.binding, access.named, 66, observation);
    if (!request.Request()) return detail::P2193StackRequestFailure(request.status());
    if (!cursor.advance(request.offset())) return Status::Malformed;
    converted.append(request.output());
  }
  const auto tail = body.substr(cursor.offset());
  using Movement = PlayerMovementInputStatus;
  const auto actions = detail::readP2225PlayerBlockActions(cursor, *layout);
  if (actions == Movement::Malformed || !detail::readP2225PlayerAuthInputTail(cursor))
    return Status::Malformed;
  if (actions == Movement::Unsupported) return Status::Unsupported;
  converted.append(tail);
  if (converted.size() > kPlayerAuthInputFrameBudget) return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline P2193InventoryStatus ConvertP2193StackRequestToP2225(
    std::string_view body, std::string& output, const P2193ItemBinding& binding,
    P2168NamedItemResolver resolve_name, InventoryRequestObservation* observation = nullptr) {
  if (body.size() > kP2168StackRequestBodyLimit) return P2193InventoryStatus::TooLarge;
  detail::P2193StackRequestReader reader(body, &binding, resolve_name, 66, observation);
  if (!reader.Requests()) return detail::P2193StackRequestFailure(reader.status());
  output = std::move(reader.output());
  return P2193InventoryStatus::Converted;
}

[[nodiscard]] inline P2193InventoryStatus ConvertP2225ActorEventToP2193(
    std::string_view body, std::string& output, const P2193ItemBinding& binding) {
  using Status = P2193InventoryStatus;
  std::size_t end = 0;
  const auto runtime = wire::readVarUInt<std::uint64_t>(body, end);
  if (!runtime || *runtime == 0) return Status::Malformed;
  detail::P2225InventoryCursor cursor(body.substr(end));
  constexpr std::uint8_t kFeed = 57;
  const auto event = cursor.byte();
  const auto data = cursor.signed32();
  const auto position_offset = cursor.offset();
  if (cursor.boolean()) {
    for (unsigned axis = 0; axis < 3; ++axis) {
      const auto bytes = cursor.take(4);
      if (bytes.size() != 4 ||
          !std::isfinite(std::bit_cast<float>(wire::little32(bytes))))
        return Status::Malformed;
    }
  }
  if (!cursor.finished()) return Status::Malformed;
  if (event == kFeed && data != 0) {
    const auto packed = std::bit_cast<std::uint32_t>(data);
    if ((packed & 0xffffU) != 0) return Status::Unsupported;
    const auto item_id = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(packed >> 16));
    const auto mapped = binding.ToTargetItemId(item_id);
    if (!mapped) return Status::Unsupported;
    const auto target = static_cast<std::uint32_t>(static_cast<std::uint16_t>(*mapped)) << 16;
    std::string converted(body.substr(0, end + 1));
    wire::appendVarUInt32(converted, (target << 1) ^ (0U - (target >> 31)));
    converted.append(cursor.since(position_offset));
    output.swap(converted);
    return Status::Converted;
  }
  if (!(event == 69 && data >= 0 && data <= 255) && !IsP2168ActorEvent(event, data))
    return Status::Unsupported;
  std::string converted(body);
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline P2193InventoryStatus ConvertP2225CompletedUsingItemToP2193(
    std::string_view body, std::string& output, const P2193ItemBinding& binding) {
  using Status = P2193InventoryStatus;
  if (body.size() != 6) return Status::Malformed;
  detail::P2225InventoryCursor cursor(body);
  const auto item_id = std::bit_cast<std::int16_t>(detail::ReadP2225ItemFixed16(cursor));
  const auto method = std::bit_cast<std::int32_t>(wire::little32(cursor.take(4)));
  const auto mapped = binding.ToTargetItemId(item_id);
  if (!mapped || method < -1 || method > 16) return Status::Unsupported;
  const auto target = static_cast<std::uint16_t>(*mapped);
  std::string converted(body);
  converted[0] = static_cast<char>(target & 0xffU);
  converted[1] = static_cast<char>(target >> 8);
  output.swap(converted);
  return Status::Converted;
}

[[nodiscard]] inline P2193InventoryStatus ValidateP2225StackResponseForP2193(
    std::string_view body) {
  using Status = P2193InventoryStatus;
  if (body.size() > kP2193InventoryBodyBudget) return Status::TooLarge;
  using Read = detail::P2225StackResponseRead;
  const auto read = detail::ReadP2225StackResponse(
      body, detail::P2225StackResponseValidation{});
  if (read == Read::Malformed) return Status::Malformed;
  if (read == Read::Unsupported) return Status::Unsupported;
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2193_GAMEPLAY_H_
