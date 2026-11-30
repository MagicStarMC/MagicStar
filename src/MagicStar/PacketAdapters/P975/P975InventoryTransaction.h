#pragma once

#include "MagicStar/PacketAdapters/P975/P975Inventory.h"
#include "MagicStar/PacketAdapters/P1001/P1001InventoryTransaction.h"
#include "MagicStar/PacketAdapters/P924/P924Wire.h"

namespace magicstar::packet_adapters {
struct P975TransactionResolvers {
  P975ItemResolvers item;
  std::function<std::optional<std::uint32_t>(const std::array<std::int32_t, 3>&)> block;
};
namespace detail {
inline P975InventoryStatus ReadP975TransactionActions(
    P2225InventoryCursor& cursor, P2225InventoryWriter& writer,
    const P975TransactionResolvers& resolve, decltype(&ProjectP2225BlockNetworkIdToP975) projectItemBlock =
        ProjectP2225BlockNetworkIdToP975) {
  using Status = P975InventoryStatus;
  auto count = cursor.var32();
  if (count > 512) return Status::TooLarge;
  if (!cursor.countFits(count, 4)) return Status::Malformed;
  writer.var32(count);
  for (std::uint32_t index = 0; index < count; ++index) {
    auto source = cursor.var32(); writer.var32(source);
    if (source == 0 || source == 99999) {
      auto window = cursor.signed32();
      if (window < -128 || window > 127) writer.unsupported();
      writer.one(); char byte = static_cast<char>(window); writer.append(std::string_view(&byte, 1));
    } else { writer.zero(); }
    if (source == 2) { writer.one(); writer.var32(cursor.var32()); }
    else { writer.zero(); }
    if (source != 0 && source != 2 && source != 3 && source != 99999) return Status::Unsupported;
    writer.var32(cursor.var32());
    for (unsigned item_index = 0; item_index < 2; ++item_index) {
      P2225ItemInstanceNewView item;
      if (!ReadP975LegacyItem(cursor, item)) return Status::Malformed;
      WriteP2225ItemFromP975(item, writer, resolve.item, projectItemBlock);
    }
  }
  return cursor.valid() ? Status::Converted : Status::Malformed;
}
enum class LegacyItemUseLayout { WithCooldown, P924, SignedPosition, BeforePrediction, BeforePredictionSignedPosition };

template <LegacyItemUseLayout Layout = LegacyItemUseLayout::WithCooldown>
inline P975InventoryStatus ReadP975Use(
    P2225InventoryCursor& cursor, P2225InventoryWriter& writer,
    const P975TransactionResolvers& resolve, std::uint32_t variant,
    P1001ActorInteraction& actor,
    decltype(&ProjectP2225BlockNetworkIdToP975) projectItemBlock = ProjectP2225BlockNetworkIdToP975,
    decltype(&ProjectP2225BlockNetworkIdToP975) projectWorldBlock = ProjectP2225TerrainBlockToP975) {
  using Status = P975InventoryStatus;
  if (variant == 3) {
    auto start = cursor.offset();
    for (unsigned index = 0; index < 10; ++index) {
      auto byte = cursor.byte();
      if (!cursor.valid() || (index == 9 && byte > 1)) return Status::Malformed;
      actor.runtimeId |= static_cast<std::uint64_t>(byte & 0x7fU) << (index * 7);
      if ((byte & 0x80U) == 0) break;
    }
    writer.append(cursor.since(start));
  }
  auto action = cursor.var32(); P975Signed32(writer, static_cast<std::int32_t>(action));
  std::array<std::int32_t, 3> position{};
  constexpr bool hasPrediction = Layout != LegacyItemUseLayout::BeforePrediction
      && Layout != LegacyItemUseLayout::BeforePredictionSignedPosition;
  if (variant == 2) {
    auto trigger = hasPrediction ? cursor.var32() : 0;
    if (trigger > 2) writer.unsupported();
    char byte = static_cast<char>(trigger); writer.append(std::string_view(&byte, 1));
    position[0] = cursor.signed32();
    if constexpr (Layout == LegacyItemUseLayout::P924 || Layout == LegacyItemUseLayout::BeforePrediction)
      position[1] = std::bit_cast<std::int32_t>(cursor.var32());
    else position[1] = cursor.signed32();
    position[2] = cursor.signed32();
    for (auto coordinate : position) P975Signed32(writer, coordinate);
    auto face = cursor.signed32();
    if (face < -1 || face > 5) {
      if (action == 1) face = -1;
      else writer.unsupported();
    }
    byte = static_cast<char>(face); writer.append(std::string_view(&byte, 1));
  }
  auto slot = cursor.signed32(); P975Signed32(writer, slot);
  if (variant != 4) writer.zero();
  P2225ItemInstanceNewView item;
  if (!ReadP975LegacyItem(cursor, item)) return Status::Malformed;
  WriteP2225ItemFromP975(item, writer, resolve.item, projectItemBlock);
  auto start = cursor.offset();
  for (unsigned index = 0; index < (variant == 4 ? 3U : 6U); ++index) {
    auto bytes = cursor.take(4);
    if (bytes.size() != 4 || !std::isfinite(std::bit_cast<float>(wire::little32(bytes)))) return Status::Malformed;
  }
  writer.append(cursor.since(start));
  if (variant == 4) writer.zero();
  if (variant == 2) {
    auto block = cursor.var32();
    std::optional<std::uint32_t> native;
    if (action == 1) native = 0;
    else {
      native = resolve.block ? resolve.block(position) : std::nullopt;
      auto projected = native ? projectWorldBlock(*native) : std::nullopt;
      if (!projected || *projected != block) { writer.unsupported(); native.reset(); }
    }
    writer.var32(native.value_or(0));
    auto prediction = hasPrediction ? cursor.var32() : 0;
    const auto cooldown = Layout == LegacyItemUseLayout::WithCooldown ? cursor.byte() : 0;
    if (prediction > 1 || cooldown > 1) return Status::Malformed;
    prediction ? writer.one() : writer.zero();
    cooldown ? writer.one() : writer.zero();
  }
  const bool hasSlot = (slot >= 0 && slot <= 8) || (slot == -1 && item.item_id == 0);
  if (action > (variant == 2 ? 3U : 1U) || !hasSlot || (variant == 3 && actor.runtimeId == 0))
    writer.unsupported();
  actor.action = static_cast<std::int32_t>(action);
  return cursor.valid() ? Status::Converted : Status::Malformed;
}
enum class LegacyRequestLayout { Standalone, Embedded };

inline P975InventoryStatus ReadP975Request(
    P2225InventoryCursor& cursor, P2225InventoryWriter& writer, LegacyRequestLayout layout) {
  const auto request = cursor.signed32();
  if (!cursor.valid()) return P975InventoryStatus::Malformed;
  P975Signed32(writer, request);
  const bool hasNativeSlots = request < -1 && request % 2 == 0;
  if (hasNativeSlots) {
    writer.one();
    return copyP1001LegacySlots(cursor, writer);
  }
  writer.zero();
  if (layout == LegacyRequestLayout::Standalone && request != 0) {
    const auto count = cursor.var32();
    if (!cursor.valid()) return P975InventoryStatus::Malformed;
    if (count != 0) return P975InventoryStatus::Unsupported;
  }
  return cursor.valid() ? P975InventoryStatus::Converted : P975InventoryStatus::Malformed;
}

class P975TransactionReplyWriter {
 public:
  explicit P975TransactionReplyWriter(const P975ItemResolvers& resolve) : resolve_(resolve) {}

  void Header(const P2225TransactionHeaderView& header) {
    if (header.has_legacy != (header.request < -1 && header.request % 2 == 0))
      writer_.unsupported();
    P975Signed32(writer_, header.request);
    P2225InventoryCursor request(header.request_bytes);
    request.signed32();
    request.boolean();
    if (header.has_legacy) {
      auto status = copyP1001LegacySlots(request, writer_);
      if (status == P975InventoryStatus::TooLarge) too_large_ = true;
    } else if (header.request != 0) {
      // 975 requires a slots array for every nonzero request, including -1.
      writer_.zero();
    }
    writer_.append(header.variant_bytes);
    writer_.append(header.action_count_bytes);
  }

  void Action(const P2225TransactionActionView& action) {
    if ((action.source != 0 && action.source != 2 && action.source != 3 && action.source != 99999) ||
        action.has_window != (action.source == 0 || action.source == 99999) ||
        action.has_flags != (action.source == 2))
      writer_.unsupported();
    writer_.append(action.source_bytes);
    if (action.has_window)
      P975Signed32(writer_, std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(action.window_bytes[1])));
    if (action.has_flags) writer_.append(action.flags_bytes.substr(1));
    writer_.append(action.slot_bytes);
    WriteP975Item<P975LegacyItemEncoding>(action.old_item, writer_, resolve_);
    WriteP975Item<P975LegacyItemEncoding>(action.new_item, writer_, resolve_);
  }

  void UseItem(const P2225TransactionUseView& use) {
    P2225InventoryCursor prefix(use.prefix_bytes);
    auto action = prefix.signed32();
    auto trigger = prefix.byte();
    writer_.var32(static_cast<std::uint32_t>(action));
    writer_.var32(trigger);
    auto start = prefix.offset();
    for (unsigned index = 0; index < 3; ++index) prefix.signed32();
    writer_.append(prefix.since(start));
    auto face = prefix.byte();
    P975Signed32(writer_, face == 255 ? -1 : face);
    P975Signed32(writer_, prefix.signed32());
    WriteItemAndVectors(use, 3);
    if (trigger > 2 || (face > 5 && face != 255)) writer_.unsupported();
    // Transaction claims require an exact block state, never a display alias.
    auto block = use.block == 0 ? std::optional<std::uint32_t>{0}
                                : ProjectP2225BlockNetworkIdToP975(use.block);
    if (!block) writer_.unsupported();
    writer_.var32(block.value_or(0));
    writer_.var32(static_cast<std::uint8_t>(use.prediction_bytes[0]));
    writer_.append(use.prediction_bytes.substr(1));
  }

  void UseItemOnActor(const P2225TransactionUseView& use) {
    P2225InventoryCursor prefix(use.prefix_bytes);
    auto start = prefix.offset();
    for (unsigned index = 0; index < 10; ++index)
      if ((prefix.byte() & 0x80U) == 0) break;
    writer_.append(prefix.since(start));
    writer_.var32(static_cast<std::uint32_t>(prefix.signed32()));
    P975Signed32(writer_, prefix.signed32());
    if (!use.runtime_nonzero) writer_.unsupported();
    WriteItemAndVectors(use, 1);
  }

  void ReleaseItem(const P2225TransactionUseView& use) {
    P2225InventoryCursor prefix(use.prefix_bytes);
    writer_.var32(static_cast<std::uint32_t>(prefix.signed32()));
    P975Signed32(writer_, prefix.signed32());
    WriteItemAndVectors(use, 1);
  }

  P975InventoryStatus Finish(const P2225InventoryCursor& cursor, std::string& output) {
    if (too_large_) return P975InventoryStatus::TooLarge;
    return writer_.finish(cursor, false, output);
  }

 private:
  void WriteItemAndVectors(const P2225TransactionUseView& use, std::int32_t maximum) {
    if (use.action < 0 || use.action > maximum || use.slot < 0 || use.slot > 8 || use.hand != 0)
      writer_.unsupported();
    WriteP975Item<P975LegacyItemEncoding>(use.item, writer_, resolve_);
    writer_.append(use.vector_bytes);
  }
  const P975ItemResolvers& resolve_;
  P2225InventoryWriter writer_;
  bool too_large_ = false;
};
} // namespace detail

[[nodiscard]] inline P975InventoryStatus ConvertP2225InventoryTransactionBodyToP975(
    std::string_view body, std::string& output, const P975ItemResolvers& resolve = {}) {
  using Status = P975InventoryStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P975TransactionReplyWriter visitor(resolve);
  auto status = detail::ReadP2225InventoryTransaction(cursor, visitor);
  if (status == detail::P2225TransactionReadStatus::Malformed) return Status::Malformed;
  if (status == detail::P2225TransactionReadStatus::TooLarge) return Status::TooLarge;
  return visitor.Finish(cursor, output);
}

[[nodiscard]] inline P975InventoryStatus ConvertP975ItemInteractionPrefixToP2225(
    std::string_view bytes, std::size_t& consumed, std::string& output,
    const P975TransactionResolvers& resolve = {}) {
  using Status = P975InventoryStatus;
  detail::P2225InventoryCursor cursor(bytes); detail::P2225InventoryWriter writer;
  auto status = detail::ReadP975Request(cursor, writer, detail::LegacyRequestLayout::Embedded);
  if (status != Status::Converted) return status;
  status = detail::ReadP975TransactionActions(cursor, writer, resolve);
  if (status != Status::Converted) return status;
  P1001ActorInteraction actor;
  status = detail::ReadP975Use(cursor, writer, resolve, 2, actor);
  if (status != Status::Converted) return status;
  auto size = cursor.offset();
  detail::P2225InventoryCursor complete(bytes.substr(0, size)); complete.take(size);
  status = writer.finish(complete, false, output);
  if (status == Status::Converted) consumed = size;
  return status;
}
[[nodiscard]] inline P975InventoryStatus ConvertP975InventoryTransactionBodyToP2225(
    std::string_view body, std::string& output, const P975TransactionResolvers& resolve = {},
    P1001ActorInteraction* observed_actor = nullptr) {
  using Status = P975InventoryStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body); detail::P2225InventoryWriter writer;
  auto status = detail::ReadP975Request(cursor, writer, detail::LegacyRequestLayout::Standalone);
  if (status != Status::Converted) return status;
  auto variant = cursor.var32();
  if (!cursor.valid() || variant > 4) return Status::Malformed;
  writer.var32(variant);
  status = detail::ReadP975TransactionActions(cursor, writer, resolve);
  if (status != Status::Converted) return status;
  P1001ActorInteraction actor;
  if (variant >= 2) {
    status = detail::ReadP975Use(cursor, writer, resolve, variant, actor);
    if (status != Status::Converted) return status;
  }
  status = writer.finish(cursor, false, output);
  if (status == Status::Converted && observed_actor) *observed_actor = actor;
  return status;
}
[[nodiscard]] inline P975InventoryStatus ConvertP975InventoryTransactionFrameToP2225(
    std::string_view frame, std::string& output, const P975TransactionResolvers& resolve = {},
    P1001ActorInteraction* observed_actor = nullptr) {
  if (frame.size() > kP2225InventoryBodyBudget) return P975InventoryStatus::TooLarge;
  std::size_t offset = 0;
  auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
  if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 30) return P975InventoryStatus::Malformed;
  std::string body; P1001ActorInteraction actor;
  auto status = ConvertP975InventoryTransactionBodyToP2225(frame.substr(offset), body, resolve, &actor);
  if (status != P975InventoryStatus::Converted) return status;
  std::string converted(frame.substr(0, offset)); converted.append(body);
  if (converted.size() > kP2225InventoryBodyBudget) return P975InventoryStatus::TooLarge;
  output.swap(converted);
  if (observed_actor) *observed_actor = actor;
  return status;
}
} // namespace magicstar::packet_adapters
