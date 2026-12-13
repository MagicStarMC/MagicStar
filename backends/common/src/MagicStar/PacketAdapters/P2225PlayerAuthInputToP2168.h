#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2168PlayerAuthInput.h"
#include "MagicStar/PacketAdapters/P2225BasicStackRequestToP2168.h"
#include "MagicStar/PacketAdapters/P2225ItemUseToP2168.h"
#include "MagicStar/PacketAdapters/P2225PlayerAuthInput.h"

namespace magicstar::packet_adapters {
namespace detail {

[[nodiscard]] inline bool MatchesEmbeddedBreakActions(
    std::string_view block_actions, const P2225TransactionUseView& use) {
  constexpr std::array kDestroySequence{0, 26};  // StartDestroyBlock, PredictDestroyBlock.
  P2225InventoryCursor actions(block_actions);
  if (!actions.boolean() || actions.var32() != kDestroySequence.size()) return false;
  for (const auto action : kDestroySequence) {
    if (actions.signed32() != action) return false;
    for (const auto coordinate : use.coordinates) {
      if (actions.signed32() != coordinate) return false;
    }
    if (actions.signed32() != use.face) return false;
  }
  return actions.finished();
}

}  // namespace detail

[[nodiscard]] inline P2168InventoryStatus ConvertP2225PlayerAuthInputToP2168(
    std::string_view body, std::string& output, const P2225ToP2168ItemAccess& access,
    const P2168LoadedBlockLookup& loaded_block = {}) {
  using Status = P2168InventoryStatus;
  constexpr std::size_t kFlagsOffset = 8 * sizeof(float);
  constexpr std::size_t kPerformItemInteraction = 34;
  constexpr std::size_t kPerformBlockActions = 35;
  constexpr std::size_t kPerformItemStackRequest = 36;
  if (body.size() > kP2168PlayerAuthInputBodyBudget) return Status::TooLarge;

  detail::PlayerAuthInputCursor cursor(body);
  const auto layout = detail::readP2225PlayerAuthInputPrefix(cursor);
  if (!layout) return Status::Malformed;
  if (layout->inputMode > 3 || (layout->playMode > 2 && layout->playMode != 7) ||
      layout->interactionModel > 2)
    return Status::Unsupported;

  const auto prefix_end = cursor.offset();
  const auto interaction_present = cursor.presence();
  if (!interaction_present) return Status::Malformed;
  detail::P2225ItemUseForP2168 item_interaction;
  if (*interaction_present) {
    if (!layout->flags[kPerformItemInteraction]) return Status::Unsupported;
    std::size_t consumed = 0;
    const auto status = detail::ReadP2225ItemInteractionForP2168(
        body.substr(cursor.offset()), item_interaction, consumed);
    if (status != Status::Converted) return status;
    if (!cursor.advance(consumed)) return Status::Malformed;
  }

  const auto stack_request_present = cursor.presence();
  if (!stack_request_present) return Status::Malformed;
  std::string stack_request;
  if (*stack_request_present) {
    if (!layout->flags[kPerformItemStackRequest]) return Status::Unsupported;
    std::size_t consumed = 0;
    const auto status = ConvertP2225SingleBasicStackRequestPrefixToP2168(
        body.substr(cursor.offset()), consumed, stack_request);
    if (status != Status::Converted) return status;
    if (!cursor.advance(consumed)) return Status::Malformed;
  }
  const auto block_actions_start = cursor.offset();
  const auto block_actions_status = detail::readP2225PlayerBlockActions(cursor, *layout);
  if (block_actions_status == PlayerMovementInputStatus::Malformed) return Status::Malformed;
  const auto block_actions = body.substr(block_actions_start, cursor.offset() - block_actions_start);

  const auto rotation = cursor.presence();
  const auto rotation_start = cursor.offset();
  if (!rotation || (*rotation && !cursor.floats(2))) return Status::Malformed;
  const auto rotation_end = cursor.offset();
  const auto vehicle = cursor.presence();
  const auto vehicle_start = cursor.offset();
  if (!vehicle || (*vehicle && !cursor.var64())) return Status::Malformed;
  const auto tail_start = cursor.offset();
  if (!cursor.floats(7) || !cursor.end()) return Status::Malformed;
  if (block_actions_status == PlayerMovementInputStatus::Unsupported ||
      (layout->flags[kPerformBlockActions] && block_actions.front() == '\0'))
    return Status::Unsupported;
  // Keep legacy destruction tied to the authored completion sequence in the same frame.
  if (item_interaction.IsBreakBlock() &&
      (*stack_request_present || !detail::MatchesEmbeddedBreakActions(block_actions, item_interaction.use)))
    return Status::Unsupported;

  // A valid interaction prefix alone must not trigger a world lookup.
  std::string interaction;
  if (*interaction_present) {
    const auto status = detail::WriteP2168EmbeddedItemInteraction(item_interaction, interaction, access, loaded_block);
    if (status != Status::Converted) return status;
  }

  detail::P2168InputWriter writer(kP2168PlayerAuthInputBodyBudget);
  writer.Append(body.substr(0, kFlagsOffset));
  writer.Byte(1);
  writer.Append(body.substr(kFlagsOffset, prefix_end - kFlagsOffset));
  // Match the 2168 writer's explicit outer presence even for absent values.
  writer.Byte(1);
  writer.Byte(*interaction_present);
  writer.Append(interaction);
  writer.Byte(1);
  writer.Byte(*stack_request_present);
  writer.Append(stack_request);
  writer.Byte(1);
  writer.Append(block_actions);
  writer.Byte(1);
  writer.Byte(*rotation);
  writer.Append(body.substr(rotation_start, rotation_end - rotation_start));
  writer.Byte(1);
  writer.Byte(*vehicle);
  writer.Append(body.substr(vehicle_start, tail_start - vehicle_start));
  writer.Append(body.substr(tail_start));
  if (writer.too_large()) return Status::TooLarge;
  output = writer.Release();
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
