#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225InventoryTransactionToP2193.h"
#include "MagicStar/PacketAdapters/P2225PlayerAuthInput.h"
#include "MagicStar/PacketAdapters/P2225StackRequestToP2193.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline P2193InventoryStatus ConvertP2225PlayerAuthInputToP2193(
    std::string_view body, std::string& output, const P2225ToP2193TransactionAccess& access) {
  using Status = P2193InventoryStatus;
  using Movement = PlayerMovementInputStatus;
  if (body.size() > kPlayerAuthInputFrameBudget) return Status::TooLarge;
  detail::PlayerAuthInputCursor cursor(body);
  const auto layout = detail::readP2225PlayerAuthInputPrefix(cursor);
  if (!layout) return Status::Malformed;

  const auto has_interaction = cursor.presence();
  if (!has_interaction) return Status::Malformed;
  const auto interaction_start = cursor.offset();
  std::size_t interaction_size = 0;
  std::string interaction;
  if (*has_interaction) {
    if (!layout->flags[34]) return Status::Unsupported;
    const auto status = ConvertP2225ItemInteractionPrefixToP2193(
        body.substr(interaction_start), interaction_size, interaction, access);
    if (status != Status::Converted) return status;
    if (!cursor.advance(interaction_size)) return Status::Malformed;
  }

  const auto has_stack_request = cursor.presence();
  if (!has_stack_request) return Status::Malformed;
  const auto stack_request_start = cursor.offset();
  std::size_t stack_request_size = 0;
  std::string stack_request;
  if (*has_stack_request) {
    if (!layout->flags[36]) return Status::Unsupported;
    const auto status = ConvertP2225SingleStackRequestPrefixToP2193(
        body.substr(stack_request_start), stack_request_size, stack_request, access.item);
    if (status != Status::Converted) return status;
    if (!cursor.advance(stack_request_size)) return Status::Malformed;
  }

  const auto block_actions_start = cursor.offset();
  const auto actions = detail::readP2225PlayerBlockActions(cursor, *layout);
  if (actions == Movement::Malformed || !detail::readP2225PlayerAuthInputTail(cursor))
    return Status::Malformed;
  if (actions == Movement::Unsupported) return Status::Unsupported;

  // Use source offsets so either replacement can change its wire length independently.
  const auto target_size = body.size() - interaction_size - stack_request_size +
                           interaction.size() + stack_request.size();
  if (target_size > kPlayerAuthInputFrameBudget) return Status::TooLarge;
  std::string converted;
  converted.reserve(target_size);
  converted.append(body.substr(0, interaction_start));
  converted.append(interaction);
  converted.append(body.substr(interaction_start + interaction_size,
                               stack_request_start - interaction_start - interaction_size));
  converted.append(stack_request);
  converted.append(body.substr(block_actions_start));
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
