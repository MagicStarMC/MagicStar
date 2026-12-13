#pragma once

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P1001MainHandItem.h"
#include "MagicStar/PacketAdapters/P1001PersonalInventoryPackets.h"
#include "MagicStar/PacketAdapters/P2225InventoryTransactionReader.h"

namespace magicstar::packet_adapters {

namespace p1001_backend {
inline constexpr std::uint32_t kInventoryTransaction = 30;
}  // namespace p1001_backend

using P1001BlockPosition = std::array<std::int32_t, 3>;

struct P1001MiningTarget {
  P1001BlockPosition position;
  std::int32_t face;

  bool operator==(const P1001MiningTarget&) const = default;
};

struct P1001ContainerBlockIdentity {
  std::uint32_t backend_id;
  std::uint32_t client_id;
  P1001ContainerType type = P1001ContainerType::Chest;
};

struct P1001WorldContainerRequest {
  P1001ContainerType type;
  P1001BlockPosition coordinates;
};

using P1001LoadedContainerLookup =
    std::function<std::optional<P1001ContainerBlockIdentity>(const P1001BlockPosition&)>;
using P1001ChestBlockIdentity = P1001ContainerBlockIdentity;
using P1001LoadedChestLookup = P1001LoadedContainerLookup;
using P1001LoadedBlockLookup =
    std::function<std::optional<std::uint32_t>(const P1001BlockPosition&)>;

namespace detail {

inline constexpr std::uint32_t kP1001UseItem = 2;
inline constexpr std::uint32_t kP1001ReleaseItem = 4;

struct P1001MainHandUse {
  P2225TransactionHeaderView header;
  P2225TransactionUseView use;
  bool has_actions = false;

  void Header(const P2225TransactionHeaderView& fields) { header = fields; }
  void Action(const P2225TransactionActionView&) { has_actions = true; }
  void UseItem(const P2225TransactionUseView& fields) { use = fields; }
  void UseItemOnActor(const P2225TransactionUseView&) {}
  void ReleaseItem(const P2225TransactionUseView& fields) { use = fields; }

  [[nodiscard]] bool MainHandHotbar() const {
    return header.request == 0 && !header.has_legacy && !has_actions &&
           use.hand == 0 && use.slot >= 0 && use.slot <= 8;
  }
  [[nodiscard]] bool ClickAir() const {
    return use.action == 1 && use.trigger <= 2 && use.face == 255 && use.block == 0;
  }
  [[nodiscard]] bool ClickBlock() const {
    return use.action == 0 && use.trigger == 1 && use.face <= 5 && use.block != 0;
  }
  [[nodiscard]] bool BreakBlock() const {
    return use.action == 2 && use.trigger == 1 && use.face <= 5 && use.block != 0;
  }
  [[nodiscard]] bool EmptyHandContainerClick() const {
    return ClickBlock() && use.item.raw_bytes == kP1001EmptyInventoryItem;
  }
};

inline void AppendP1001UseSigned(std::string& output, std::int32_t value) {
  const auto bits = std::bit_cast<std::uint32_t>(value);
  wire::appendVarUInt32(output, (bits << 1) ^ (0U - (bits >> 31)));
}

[[nodiscard]] inline bool MatchesP1001EmbeddedBreakActions(
    const P2225TransactionUseView& use, std::string_view block_actions) {
  // Require this frame to carry both start and predicted completion for the claimed block.
  constexpr std::array<std::int32_t, 2> expected_actions{0, 26};
  P2225InventoryCursor actions(block_actions);
  if (actions.signed32() != static_cast<std::int32_t>(expected_actions.size())) return false;
  for (const auto expected : expected_actions) {
    if (actions.signed32() != expected) return false;
    for (const auto coordinate : use.coordinates) {
      if (actions.signed32() != coordinate) return false;
    }
    if (actions.signed32() != use.face) return false;
  }
  return actions.finished();
}

[[nodiscard]] inline P2225InventoryConversionStatus AppendP2225UseForP1001Input(
    std::string& converted, const P1001MainHandUse& interaction, const P1001MainHandItemAccess& access,
    const P1001LoadedBlockLookup& lookup_block, std::string_view block_actions,
    const std::optional<P1001MiningTarget>& cross_frame_prediction) {
  using Status = P2225InventoryConversionStatus;
  const auto& use = interaction.use;
  if (!interaction.MainHandHotbar() || use.item.item_id == 0) return Status::Unsupported;

  std::uint32_t backend_block = 0;
  std::int32_t face = -1;
  const auto breaking = interaction.BreakBlock();
  if (!breaking && !block_actions.empty()) return Status::Unsupported;
  if (!interaction.ClickAir()) {
    const auto placing = interaction.ClickBlock() && use.item.block_network_id != 0;
    const auto matched_break = breaking && use.item.block_network_id == 0 &&
        (cross_frame_prediction == P1001MiningTarget{use.coordinates, use.face} ||
         MatchesP1001EmbeddedBreakActions(use, block_actions));
    if ((!placing && !matched_break) || !lookup_block || !access.exact_blocks ||
        !access.exact_blocks->lookup) return Status::Unsupported;
    const auto loaded = lookup_block(use.coordinates);
    if (!loaded || access.exact_blocks->ProjectBlock(*loaded) != use.block) return Status::Unsupported;
    backend_block = *loaded;
    face = use.face;
  }

  converted.append("\0\0", 2);  // Embedded 1001 omits the empty legacy slot list.
  wire::appendVarUInt32(converted, static_cast<std::uint32_t>(use.action));
  wire::appendVarUInt32(converted, use.trigger);
  for (const auto coordinate : use.coordinates) AppendP1001UseSigned(converted, coordinate);
  AppendP1001UseSigned(converted, face);
  AppendP1001UseSigned(converted, use.slot);
  const auto status = AppendP2225MainHandItemForP1001(converted, use.item, access);
  if (status != Status::Converted) return status;
  converted.append(use.vector_bytes);
  wire::appendVarUInt32(converted, backend_block);
  converted.append(use.prediction_bytes);
  return Status::Converted;
}

}  // namespace detail

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225MainHandTransactionToP1001(
    std::string_view body, std::string& output, const P1001MainHandItemAccess& access,
    const P1001LoadedContainerLookup& lookup = {},
    std::optional<P1001WorldContainerRequest>* world_container_open = nullptr) {
  using Status = P2225InventoryConversionStatus;
  using ReadStatus = detail::P2225TransactionReadStatus;
  if (body.size() > kP1001MainHandItemBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P1001MainHandUse transaction;
  switch (detail::ReadP2225InventoryTransaction(cursor, transaction)) {
    case ReadStatus::Malformed: return Status::Malformed;
    case ReadStatus::TooLarge: return Status::TooLarge;
    case ReadStatus::Parsed: break;
  }
  const auto& header = transaction.header;
  const auto& use = transaction.use;
  const bool use_item = header.variant == detail::kP1001UseItem;
  const bool click_air = use_item && transaction.ClickAir();
  const bool container_click = use_item && transaction.EmptyHandContainerClick();
  const bool release = header.variant == detail::kP1001ReleaseItem && use.action == 0;
  if (!transaction.MainHandHotbar()) return Status::Unsupported;

  std::uint32_t backend_block = 0;
  std::optional<P1001WorldContainerRequest> opened_container;
  if (container_click) {
    if (!lookup) return Status::Unsupported;
    const auto container = lookup(use.coordinates);
    if (!container || !IsP1001WorldContainer(container->type) ||
        container->backend_id == 0 || container->client_id != use.block) return Status::Unsupported;
    backend_block = container->backend_id;
    opened_container = P1001WorldContainerRequest{container->type, use.coordinates};
  } else if ((!click_air && !release) || use.item.item_id == 0) {
    return Status::Unsupported;
  }

  std::string converted;
  converted.reserve(body.size());
  converted.append(header.request_bytes);
  converted.push_back('\1');
  converted.append(header.variant_bytes);
  converted.push_back('\1');
  converted.append(header.action_count_bytes);
  converted.append(use.prefix_bytes);
  if (container_click) {
    converted.append(use.item.raw_bytes);
  } else {
    const auto status = detail::AppendP2225MainHandItemForP1001(converted, use.item, access);
    if (status != Status::Converted) return status;
  }
  converted.append(use.vector_bytes);
  if (use_item) {
    wire::appendVarUInt32(converted, backend_block);
    converted.append(use.prediction_bytes);
  }
  if (converted.size() > kP1001MainHandItemBodyBudget) return Status::TooLarge;
  output.swap(converted);
  if (world_container_open) *world_container_open = opened_container;
  return Status::Converted;
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP1001MainHandConsumeToP2225(
    std::string_view body, std::string& output, const P1001ToP2225ItemBinding& binding,
    const P1001ExactBlockProjection* exact_blocks = nullptr) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP1001MainHandItemBodyBudget) return Status::TooLarge;

  detail::P2225InventoryCursor cursor(body);
  const auto request = cursor.signed32();
  const auto has_legacy = cursor.boolean();
  if (!cursor.valid()) return Status::Malformed;
  if (request != 0 || has_legacy) return Status::Unsupported;
  if (!cursor.boolean()) return Status::Malformed;  // Required old variant presence.
  const auto variant = cursor.var32();
  if (!cursor.valid()) return Status::Malformed;
  if (variant != detail::kP1001ReleaseItem) return Status::Unsupported;
  if (!cursor.boolean()) return Status::Malformed;  // Required old action-list presence.
  const auto count = cursor.var32();
  if (!cursor.valid()) return Status::Malformed;
  if (count != 1) return Status::Unsupported;

  const auto source = cursor.var32();
  if (!cursor.valid()) return Status::Malformed;
  if (source != 0) return Status::Unsupported;
  if (!cursor.boolean() || !cursor.boolean()) return Status::Malformed;
  const auto window = cursor.byte();
  if (!cursor.boolean()) return Status::Malformed;
  const auto has_flags = cursor.boolean();
  if (!cursor.valid()) return Status::Malformed;
  if (window != 0 || has_flags) return Status::Unsupported;
  const auto slot = cursor.var32();
  if (!cursor.valid()) return Status::Malformed;
  if (slot > 8) return Status::Unsupported;

  detail::P2225InventoryWriter writer;
  writer.append(std::string_view("\0\0\4\1\0\1\0\0", 8));
  writer.var32(slot);
  for (unsigned item = 0; item < 2; ++item) {
    const auto status = detail::AppendP1001InventoryItemForP2225(cursor, writer, binding, exact_blocks);
    if (status != Status::Converted) return status;
  }
  const auto action = cursor.signed32();
  const auto use_slot = cursor.signed32();
  if (!cursor.valid()) return Status::Malformed;
  if (action != 1 || use_slot != static_cast<std::int32_t>(slot)) return Status::Unsupported;
  writer.var32(2);  // Signed Consume action, encoded with ZigZag.
  writer.var32(slot << 1);
  const auto held_start = cursor.offset();
  const auto held_status = detail::AppendP1001InventoryItemForP2225(cursor, writer, binding, exact_blocks);
  if (held_status != Status::Converted) return held_status;
  if (cursor.since(held_start) == detail::kP1001EmptyInventoryItem) writer.unsupported();
  const auto head_start = cursor.offset();
  for (unsigned axis = 0; axis < 3; ++axis) {
    const auto bytes = cursor.take(sizeof(float));
    if (!cursor.valid() || !std::isfinite(std::bit_cast<float>(wire::little32(bytes)))) {
      return Status::Malformed;
    }
  }
  writer.append(cursor.since(head_start));
  writer.zero();  // 1001 implied the main hand.
  return detail::FinishP1001MainHandItemForP2225(cursor, writer, output);
}

}  // namespace magicstar::packet_adapters
