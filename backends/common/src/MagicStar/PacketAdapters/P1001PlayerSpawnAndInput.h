#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P1001InventoryUse.h"
#include "MagicStar/PacketAdapters/P1001PersonalInventoryStack.h"
#include "MagicStar/PacketAdapters/P2225PlayerAuthInput.h"

namespace magicstar::packet_adapters {

namespace p1001_backend {
inline constexpr std::uint32_t kPlayStatus = 2;
inline constexpr std::uint32_t kSetLocalPlayerAsInitialized = 113;
inline constexpr std::uint32_t kPlayerAuthInput = 144;
}  // namespace p1001_backend

struct P1001MiningProgress {
  std::uint64_t last_action_tick = 0;
  std::optional<P1001MiningTarget> target;
};

[[nodiscard]] inline PlayerAuthInputConversionStatus ValidateP1001PlayerSpawnForP2225(std::string_view body) {
  using Status = PlayerAuthInputConversionStatus;
  if (body.size() != sizeof(std::int32_t)) return Status::Malformed;
  constexpr std::string_view spawn_status("\0\0\0\3", sizeof(std::int32_t));
  return body == spawn_status ? Status::Converted : Status::Unsupported;
}

[[nodiscard]] inline std::optional<std::uint64_t> ReadP2225LocalPlayerRuntimeIdForP1001(std::string_view body) {
  std::size_t offset = 0;
  const auto runtime_id = wire::readVarUInt<std::uint64_t>(body, offset);
  if (!runtime_id || *runtime_id == 0 || offset != body.size()) return std::nullopt;
  return runtime_id;
}

namespace detail {

[[nodiscard]] inline P2225InventoryConversionStatus ReadP1001MiningActions(
    PlayerAuthInputCursor& cursor, std::string_view body, const P2225OrdinaryPlayerAuthInputLayout& layout,
    std::string& converted, std::optional<P1001MiningTarget>& active_target,
    std::optional<P1001MiningTarget>& cross_frame_prediction) {
  using Status = P2225InventoryConversionStatus;
  const auto present = cursor.presence();
  if (!present) return Status::Malformed;
  if (*present != layout.flags[35]) return Status::Unsupported;
  if (!*present) return Status::Converted;

  const auto count = cursor.var32();
  if (!count || *count > 100) return Status::Malformed;
  if (*count == 0) return Status::Unsupported;
  wire::appendVarUInt32(converted, *count << 1);  // The legacy list count is a signed VarInt.
  bool supported = true;
  for (std::uint32_t index = 0; index < *count; ++index) {
    const auto start = cursor.offset();
    const auto action = cursor.var32();
    if (!action) return Status::Malformed;
    const auto selector_end = cursor.offset();
    P2225InventoryCursor fields(body.substr(selector_end));
    P1001MiningTarget target{};
    for (auto& axis : target.position) axis = fields.signed32();
    target.face = fields.signed32();
    if (!fields.valid() || !cursor.advance(fields.offset())) return Status::Malformed;
    switch (*action) {
      case 0:         // Start.
        active_target = target.face >= 0 && target.face <= 5 ? std::optional{target} : std::nullopt;
        break;
      case 18U << 1:  // Crack.
      case 27U << 1:  // Continue.
        if (active_target != target) active_target.reset();
        break;
      case 26U << 1:  // Predict.
        if (*count == 1 && active_target == target) cross_frame_prediction = target;
        active_target.reset();
        break;
      case 1U << 1:   // Abort.
        active_target.reset();
        break;
      case 2U << 1:   // Stop has no position or face on the legacy wire.
        supported = supported && target == P1001MiningTarget{};
        active_target.reset();
        converted.append(body.substr(start, selector_end - start));
        continue;
      default:
        supported = false;
        continue;
    }
    converted.append(body.substr(start, cursor.offset() - start));
  }
  return supported ? Status::Converted : Status::Unsupported;
}

}  // namespace detail

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225PlayerInputToP1001(
    std::string_view body, std::string& output, const P1001MainHandItemAccess& item_access,
    P1001StackSlotScope stack_scope, const P1001LoadedBlockLookup& lookup_block = {},
    const std::optional<P1001MiningProgress>& previous_mining = {},
    std::optional<P1001MiningProgress>* mining_update = nullptr) {
  using Status = P2225InventoryConversionStatus;
  using ReadStatus = detail::P2225TransactionReadStatus;
  if (body.size() > kPlayerAuthInputFrameBudget) return Status::TooLarge;
  detail::PlayerAuthInputCursor cursor(body);
  const auto layout = detail::readP2225PlayerAuthInputPrefix(cursor);
  if (!layout) return Status::Malformed;
  const auto delta_end = cursor.offset();

  const auto item_present = cursor.presence();
  if (!item_present) return Status::Malformed;
  detail::P1001MainHandUse item_interaction;
  if (*item_present && layout->flags[34]) {
    if (body.size() > kP1001MainHandItemBodyBudget) return Status::TooLarge;
    detail::P2225InventoryCursor item_cursor(body.substr(cursor.offset()));
    switch (detail::ReadP2225ItemInteractionPrefix(item_cursor, item_interaction)) {
      case ReadStatus::Malformed: return Status::Malformed;
      case ReadStatus::TooLarge: return Status::TooLarge;
      case ReadStatus::Parsed: break;
    }
    if (!cursor.advance(item_cursor.offset())) return Status::Malformed;
  } else if (*item_present) {
    // 1001 has no explicit presence byte to carry an unflagged attachment.
    return Status::Unsupported;
  }
  const auto stack_present = cursor.presence();
  if (!stack_present) return Status::Malformed;
  std::string stack_request;
  if (*stack_present) {
    if (!layout->flags[36] || (*item_present && item_interaction.ClickBlock())) return Status::Unsupported;
    if (body.size() > kP1001PersonalStackRequestBodyBudget) return Status::TooLarge;
    detail::P2225InventoryCursor stack_cursor(body.substr(cursor.offset()));
    const auto status = detail::AppendP1001StackTransferRequest(stack_cursor, stack_request, stack_scope);
    if (status != Status::Converted) return status;
    if (!cursor.advance(stack_cursor.offset())) return Status::Malformed;
  }
  // Ordinary inputs can outlive a missing or dropped stop action. Only recent
  // activity on the same target may qualify a later embedded prediction.
  constexpr std::uint64_t kMaxMiningActionGap = 200;
  const bool newer_mining_tick = !previous_mining || layout->tick > previous_mining->last_action_tick;
  const bool expired = previous_mining && newer_mining_tick &&
                       layout->tick - previous_mining->last_action_tick > kMaxMiningActionGap;
  P1001MiningProgress progress = previous_mining.value_or(P1001MiningProgress{});
  if (!newer_mining_tick || expired) progress.target.reset();
  std::string block_actions;
  std::optional<P1001MiningTarget> cross_frame_prediction;
  const auto mining_status = detail::ReadP1001MiningActions(
      cursor, body, *layout, block_actions, progress.target, cross_frame_prediction);
  if (mining_status != Status::Converted) return mining_status;
  const auto vehicle_start = cursor.offset();
  if (!detail::readP2225PlayerAuthInputTail(cursor)) return Status::Malformed;
  // The old decoder reads these fields from the flags alone.
  if (body.substr(vehicle_start, 2) != std::string_view("\0\0", 2) ||
      (layout->flags[34] && !*item_present) || (layout->flags[36] && !*stack_present) ||
      (!block_actions.empty() && *stack_present) ||
      layout->flags[45] || layout->flags[46] || layout->flags[47] || layout->flags[65] ||
      layout->inputMode < 1 || layout->inputMode > 3 ||
      (layout->playMode > 2 && layout->playMode != 7) || layout->interactionModel > 2) {
    return Status::Unsupported;
  }

  constexpr std::size_t flag_count = 65;
  constexpr auto fixed_prefix_size = 8 * sizeof(float);
  // The prefix reader requires canonical VarInts. Only flag 64 occupies two
  // bytes within the shared range, and the three accepted modes each use one.
  const auto shared_fields_start =
      fixed_prefix_size + 1 + layout->flagsCount + (layout->flags[64] ? 1 : 0) + 3;
  std::array<unsigned, (flag_count + 6) / 7> flag_groups{};
  std::size_t group_count = 1;
  for (std::size_t flag = 0; flag < flag_count; ++flag) {
    if (layout->flags[flag]) {
      flag_groups[flag / 7] |= 1U << (flag % 7);
      group_count = flag / 7 + 1;
    }
  }

  std::string converted(body.substr(0, fixed_prefix_size));
  converted.reserve(body.size());
  for (std::size_t group = 0; group < group_count; ++group) {
    const auto continuation = group + 1 < group_count ? 0x80U : 0U;
    converted.push_back(static_cast<char>(flag_groups[group] | continuation));
  }
  wire::appendVarUInt32(converted, layout->inputMode);
  wire::appendVarUInt32(converted, layout->playMode);
  wire::appendVarUInt32(converted, layout->interactionModel);
  converted.append(body.substr(shared_fields_start, delta_end - shared_fields_start));
  if (*item_present) {
    const auto status =
        detail::AppendP2225UseForP1001Input(
            converted, item_interaction, item_access, lookup_block, block_actions, cross_frame_prediction);
    if (status != Status::Converted) return status;
  }
  converted.append(stack_request);
  converted.append(block_actions);
  converted.append(body.substr(vehicle_start + 2));
  auto budget = kPlayerAuthInputFrameBudget;
  if (*item_present) budget = kP1001MainHandItemBodyBudget;
  if (*stack_present && kP1001PersonalStackRequestBodyBudget < budget)
    budget = kP1001PersonalStackRequestBodyBudget;
  if (converted.size() > budget) return Status::TooLarge;
  output.swap(converted);
  if (mining_update) {
    mining_update->reset();
    if (!block_actions.empty()) {
      if (newer_mining_tick) progress.last_action_tick = layout->tick;
      else progress.target.reset();
      *mining_update = progress;
    } else if (expired && previous_mining->target) {
      *mining_update = progress;
    }
  }
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
