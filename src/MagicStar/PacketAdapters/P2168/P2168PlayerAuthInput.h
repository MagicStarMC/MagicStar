#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_PLAYER_AUTH_INPUT_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_PLAYER_AUTH_INPUT_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P2168/P2168InventoryTransaction.h"
#include "MagicStar/PacketAdapters/P2168/P2168StackRequest.h"

namespace magicstar::packet_adapters {

enum class P2168PlayerAuthInputStatus {
  Converted,
  Malformed,
  Unsupported,
  TooLarge,
};

enum class P2168PlayerAuthInputItems { None, Present };

inline constexpr std::size_t kP2168PlayerAuthInputFrameBudget = 1024 * 1024;
inline constexpr std::size_t kP2168PlayerAuthInputBodyBudget =
    kP2168PlayerAuthInputFrameBudget - 3;

struct P2168PlayerAuthInputResolvers {
  P2168TransactionResolvers transaction;
  P2168ItemAccess stack_request;
};

namespace detail {

inline P2168PlayerAuthInputStatus P2168AuthInputTransactionStatus(
    P2168TransactionStatus status) {
  using Status = P2168PlayerAuthInputStatus;
  switch (status) {
    case P2168TransactionStatus::Converted:
      return Status::Converted;
    case P2168TransactionStatus::Malformed:
      return Status::Malformed;
    case P2168TransactionStatus::Unsupported:
      return Status::Unsupported;
    case P2168TransactionStatus::TooLarge:
      return Status::TooLarge;
  }
  return Status::Malformed;
}

inline P2168PlayerAuthInputStatus P2168AuthInputStackRequestStatus(
    P2168StackRequestStatus status) {
  using Status = P2168PlayerAuthInputStatus;
  switch (status) {
    case P2168StackRequestStatus::Converted:
      return Status::Converted;
    case P2168StackRequestStatus::Malformed:
      return Status::Malformed;
    case P2168StackRequestStatus::Unsupported:
      return Status::Unsupported;
    case P2168StackRequestStatus::TooLarge:
      return Status::TooLarge;
  }
  return Status::Malformed;
}

inline bool CopyP2168AuthInputVar64(P2225InventoryCursor& cursor,
                                    std::string_view body,
                                    P2168InputWriter& writer) {
  const auto start = cursor.offset();
  auto end = start;
  if (!wire::readVarUInt<std::uint64_t>(body, end)) return false;
  writer.Append(cursor.take(end - start));
  return cursor.valid();
}

}  // namespace detail

[[nodiscard]] inline P2168PlayerAuthInputStatus
ConvertP2168PlayerAuthInputBodyToP2225(
    std::string_view body, std::string& output,
    const P2168PlayerAuthInputResolvers& resolvers = {},
    P2168PlayerAuthInputItems* items = nullptr,
    InventoryRequestObservation* observation = nullptr) {
  using Status = P2168PlayerAuthInputStatus;
  if (body.size() > kP2168PlayerAuthInputBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2168InputWriter writer(kP2168PlayerAuthInputBodyBudget);
  if (!detail::CopyP2168FiniteFloats(cursor, writer, 8))
    return Status::Malformed;
  const auto has_flags = cursor.boolean();
  if (!cursor.valid()) return Status::Malformed;
  const auto count = has_flags ? cursor.var32() : 0;
  if (!cursor.valid() || count > 66) return Status::Malformed;
  writer.Var32(count);
  std::array<bool, 66> seen{};
  for (std::uint32_t index = 0; index < count; ++index) {
    const auto start = cursor.offset();
    const auto flag = cursor.signed32();
    if (!cursor.valid() || flag < 0 || flag >= 66 || seen[flag])
      return Status::Malformed;
    seen[flag] = true;
    writer.Append(cursor.since(start));
  }
  // Native handlers also see the item-operation flags even when a peer
  // omits the corresponding payload. Treat either representation as intent.
  constexpr auto kPerformItemInteraction = 34;
  constexpr auto kPerformItemStackRequest = 36;
  bool carries_items = seen[kPerformItemInteraction] || seen[kPerformItemStackRequest];
  auto start = cursor.offset();
  const auto input_mode = cursor.var32();
  const auto play_mode = cursor.var32();
  const auto interaction_model = cursor.signed32();
  if (!cursor.valid()) return Status::Malformed;
  // Native readers reject the deprecated motion and legacy VR play modes.
  const bool supported = input_mode <= 3 &&
                         (play_mode <= 2 || play_mode == 7) &&
                         interaction_model >= 0 && interaction_model <= 2;
  writer.Append(cursor.since(start));
  if (!detail::CopyP2168FiniteFloats(cursor, writer, 2) ||
      !detail::CopyP2168AuthInputVar64(cursor, body, writer) ||
      !detail::CopyP2168FiniteFloats(cursor, writer, 3))
    return Status::Malformed;

  // Presence is carried independently of the input flags, including when an
  // outer optional is absent and therefore has no inner presence byte.
  for (unsigned field = 0; field < 5; ++field) {
    const auto present = detail::ReadP2168DoubleOptionalPresence(cursor);
    if (!cursor.valid()) return Status::Malformed;
    writer.Byte(static_cast<std::uint8_t>(present));
    if (!present) continue;
    if (field < 2) {
      carries_items = true;
      std::size_t consumed = 0;
      std::string nested;
      const auto remainder = body.substr(cursor.offset());
      const auto status =
          field == 0
              ? detail::P2168AuthInputTransactionStatus(
                    ConvertP2168ItemInteractionPrefixToP2225(
                        remainder, consumed, nested, resolvers.transaction))
              : detail::P2168AuthInputStackRequestStatus(
                    ConvertP2168SingleItemStackRequestPrefixToP2225(
                        remainder, consumed, nested, resolvers.stack_request, observation));
      if (status != Status::Converted) return status;
      (void)cursor.take(consumed);
      writer.Append(nested);
    } else if (field == 2) {
      start = cursor.offset();
      const auto action_count = cursor.var32();
      if (!cursor.valid()) return Status::Malformed;
      if (action_count > 512) return Status::TooLarge;
      if (!cursor.countFits(action_count, 5)) return Status::Malformed;
      for (std::uint32_t index = 0; index < action_count; ++index) {
        for (unsigned component = 0; component < 5; ++component)
          (void)cursor.signed32();
      }
      if (!cursor.valid()) return Status::Malformed;
      writer.Append(cursor.since(start));
    } else if (field == 3) {
      if (!detail::CopyP2168FiniteFloats(cursor, writer, 2))
        return Status::Malformed;
    } else if (!detail::CopyP2168AuthInputVar64(cursor, body, writer)) {
      return Status::Malformed;
    }
  }
  if (!detail::CopyP2168FiniteFloats(cursor, writer, 7) || !cursor.finished())
    return Status::Malformed;
  if (!supported) return Status::Unsupported;
  if (writer.too_large()) return Status::TooLarge;
  output = writer.Release();
  if (items) *items = carries_items ? P2168PlayerAuthInputItems::Present
                                  : P2168PlayerAuthInputItems::None;
  return Status::Converted;
}

[[nodiscard]] inline P2168PlayerAuthInputStatus
ConvertP2168PlayerAuthInputFrameToP2225(
    std::string_view frame, std::string& output,
    const P2168PlayerAuthInputResolvers& resolvers = {},
    P2168PlayerAuthInputItems* items = nullptr,
    InventoryRequestObservation* observation = nullptr) {
  using Status = P2168PlayerAuthInputStatus;
  if (frame.size() > kP2168PlayerAuthInputFrameBudget) return Status::TooLarge;
  std::size_t offset = 0;
  const auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
  if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 144)
    return Status::Malformed;
  std::string converted_body;
  P2168PlayerAuthInputItems converted_items;
  const auto status = ConvertP2168PlayerAuthInputBodyToP2225(
      frame.substr(offset), converted_body, resolvers, &converted_items, observation);
  if (status != Status::Converted) return status;
  std::string converted(frame.substr(0, offset));
  converted.append(converted_body);
  if (converted.size() > kP2168PlayerAuthInputFrameBudget)
    return Status::TooLarge;
  output = std::move(converted);
  if (items) *items = converted_items;
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_PLAYER_AUTH_INPUT_H_
