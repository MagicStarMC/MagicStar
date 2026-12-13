#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_INVENTORY_TRANSACTION_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_INVENTORY_TRANSACTION_H_

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P2168Item.h"

namespace magicstar::packet_adapters {

enum class P2168TransactionStatus {
  Converted,
  Malformed,
  Unsupported,
  TooLarge
};
inline constexpr std::size_t kP2168TransactionFrameBudget = 64 * 1024;
inline constexpr std::size_t kP2168TransactionBodyBudget =
    kP2168TransactionFrameBudget - 3;

struct P2168TransactionResolvers {
  P2168ItemAccess item;
  std::function<std::optional<std::uint32_t>(
      const std::array<std::int32_t, 3>&)>
      block;
};

struct P2168ActorInteraction {
  std::uint64_t runtime_id = 0;
  std::int32_t action = 0;
};

namespace detail {
class P2168InputWriter {
 public:
  explicit P2168InputWriter(std::size_t budget = kP2168TransactionBodyBudget)
      : budget_(budget) {}

  void Append(std::string_view bytes) {
    if (too_large_ || bytes.size() > budget_ - bytes_.size()) {
      too_large_ = true;
      return;
    }
    bytes_.append(bytes);
  }
  void Byte(std::uint8_t value) {
    const char byte = static_cast<char>(value);
    Append(std::string_view(&byte, 1));
  }
  void Var32(std::uint32_t value) {
    std::string encoded;
    wire::appendVarUInt32(encoded, value);
    Append(encoded);
  }
  bool too_large() const { return too_large_; }
  std::string Release() { return std::move(bytes_); }

 private:
  std::size_t budget_;
  std::string bytes_;
  bool too_large_ = false;
};

inline bool CopyP2168TransactionItem(P2225InventoryCursor& cursor,
                                     P2168InputWriter& writer,
                                     const P2168ItemAccess& access,
                                     bool& supported) {
  P2225ItemInstanceNewView item;
  if (!ReadP2225ItemInstanceNew(cursor, item)) return false;
  auto encoded = WriteP2225ItemInstanceNewFromP2168(item, access);
  if (encoded) {
    writer.Append(*encoded);
  } else {
    supported = false;
  }
  return true;
}

inline bool CopyP2168FiniteFloats(P2225InventoryCursor& cursor,
                                  P2168InputWriter& writer, unsigned count) {
  const auto start = cursor.offset();
  for (unsigned index = 0; index < count; ++index) {
    const auto bytes = cursor.take(4);
    if (bytes.size() != 4 ||
        !std::isfinite(std::bit_cast<float>(wire::little32(bytes))))
      return false;
  }
  writer.Append(cursor.since(start));
  return true;
}

inline bool ReadP2168DoubleOptionalPresence(P2225InventoryCursor& cursor) {
  // An absent outer optional has no inner presence byte.
  return cursor.boolean() && cursor.boolean();
}

struct P2168TransactionActionAddress {
  std::uint32_t source = 0;
  std::uint32_t slot = 0;
  std::optional<std::uint8_t> window;
};

template <typename Writer, typename CopyItem>
inline bool CopyP2168TransactionAction(
    P2225InventoryCursor& cursor, Writer& writer, const CopyItem& copy_item,
    bool& supported, P2168TransactionActionAddress& address) {
  address.source = cursor.var32();
  writer.Var32(address.source);
  const auto has_window = ReadP2168DoubleOptionalPresence(cursor);
  if (!cursor.valid()) return false;
  writer.Byte(has_window);
  if (has_window) {
    address.window = cursor.byte();
    writer.Byte(*address.window);
  }
  const auto has_flags = ReadP2168DoubleOptionalPresence(cursor);
  if (!cursor.valid()) return false;
  writer.Byte(has_flags);
  const auto start = cursor.offset();
  if (has_flags) (void)cursor.var32();
  address.slot = cursor.var32();
  writer.Append(cursor.since(start));
  const auto source = address.source;
  if ((source != 0 && source != 2 && source != 3 && source != 99999) ||
      has_window != (source == 0 || source == 99999) ||
      has_flags != (source == 2))
    supported = false;
  return copy_item(cursor, writer, supported) &&
         copy_item(cursor, writer, supported);
}

inline P2168TransactionStatus CopyP2168TransactionActions(
    P2225InventoryCursor& cursor, P2168InputWriter& writer,
    const P2168TransactionResolvers& resolvers, bool& supported) {
  using Status = P2168TransactionStatus;
  const auto count = cursor.var32();
  if (!cursor.valid()) return Status::Malformed;
  if (count > 512) return Status::TooLarge;
  if (!cursor.countFits(count, 20)) return Status::Malformed;
  writer.Var32(count);
  const auto copy_item = [&](P2225InventoryCursor& input,
                             P2168InputWriter& target, bool& item_supported) {
    return CopyP2168TransactionItem(input, target, resolvers.item, item_supported);
  };
  for (std::uint32_t index = 0; index < count; ++index) {
    P2168TransactionActionAddress address;
    if (!CopyP2168TransactionAction(cursor, writer, copy_item, supported, address))
      return Status::Malformed;
  }
  return Status::Converted;
}

struct P2168TransactionLegacyFields {
  std::int32_t request_id = 0;
  bool has_slots = false;
};

template <typename Writer>
inline P2168TransactionStatus CopyP2168TransactionLegacyFields(
    P2225InventoryCursor& cursor, Writer& writer,
    P2168TransactionLegacyFields& legacy) {
  using Status = P2168TransactionStatus;
  const auto start = cursor.offset();
  legacy.request_id = cursor.signed32();
  legacy.has_slots = cursor.boolean();
  if (legacy.has_slots) {
    const auto count = cursor.var32();
    if (!cursor.valid()) return Status::Malformed;
    if (count > 512) return Status::TooLarge;
    if (!cursor.countFits(count, 2)) return Status::Malformed;
    for (std::uint32_t index = 0; index < count; ++index) {
      (void)cursor.byte();
      (void)cursor.slice();
    }
  }
  if (!cursor.valid()) return Status::Malformed;
  writer.Append(cursor.since(start));
  return Status::Converted;
}

inline P2168TransactionStatus CopyP2168UseItemTail(
    P2225InventoryCursor& cursor, P2168InputWriter& writer,
    const P2168TransactionResolvers& resolvers, bool& supported) {
  using Status = P2168TransactionStatus;
  auto start = cursor.offset();
  const auto action = cursor.signed32();
  const auto trigger = cursor.byte();
  std::array<std::int32_t, 3> position{};
  for (auto& coordinate : position) coordinate = cursor.signed32();
  const auto face = cursor.byte();
  const auto slot = cursor.signed32();
  if (action < 0 || action > 3 || trigger > 2 || (face > 5 && face != 255) ||
      slot < 0 || slot > 8)
    supported = false;
  writer.Append(cursor.since(start));
  writer.Byte(0);
  if (!CopyP2168TransactionItem(cursor, writer, resolvers.item, supported) ||
      !CopyP2168FiniteFloats(cursor, writer, 6))
    return Status::Malformed;
  const auto block = cursor.var32();
  if (!cursor.valid()) return Status::Malformed;
  if (action == 1 && block == 0) {
    writer.Var32(0);
  } else {
    const auto native_block = ResolveInteractionBlockNetworkId<
        ProjectP2225TerrainBlockToP2168, ProjectP2225BlockNetworkIdToP2168>(
            block, resolvers.block ? resolvers.block(position) : std::nullopt);
    if (!native_block) supported = false;
    writer.Var32(native_block.value_or(0));
  }
  start = cursor.offset();
  const auto prediction = cursor.byte();
  const auto cooldown = cursor.byte();
  if (!cursor.valid() || prediction > 1 || cooldown > 1)
    return Status::Malformed;
  writer.Append(cursor.since(start));
  return Status::Converted;
}
}  // namespace detail

[[nodiscard]] inline P2168TransactionStatus
ConvertP2168ItemInteractionPrefixToP2225(
    std::string_view body, std::size_t& consumed, std::string& output,
    const P2168TransactionResolvers& resolvers = {}) {
  using Status = P2168TransactionStatus;
  detail::P2225InventoryCursor cursor(body);
  detail::P2168InputWriter writer;
  detail::P2168TransactionLegacyFields legacy;
  const auto legacy_status =
      detail::CopyP2168TransactionLegacyFields(cursor, writer, legacy);
  if (legacy_status != Status::Converted) return legacy_status;
  bool supported = true;
  const auto has_actions = detail::ReadP2168DoubleOptionalPresence(cursor);
  if (!cursor.valid()) return Status::Malformed;
  if (has_actions) {
    const auto action_status = detail::CopyP2168TransactionActions(
        cursor, writer, resolvers, supported);
    if (action_status != Status::Converted) return action_status;
  } else {
    writer.Var32(0);
  }
  const auto tail_status =
      detail::CopyP2168UseItemTail(cursor, writer, resolvers, supported);
  if (tail_status != Status::Converted) return tail_status;
  if (!supported) return Status::Unsupported;
  if (cursor.offset() > kP2168TransactionBodyBudget || writer.too_large())
    return Status::TooLarge;
  consumed = cursor.offset();
  output = writer.Release();
  return Status::Converted;
}

[[nodiscard]] inline P2168TransactionStatus
ConvertP2168InventoryTransactionBodyToP2225(
    std::string_view body, std::string& output,
    const P2168TransactionResolvers& resolvers = {},
    P2168ActorInteraction* observed_actor = nullptr) {
  using Status = P2168TransactionStatus;
  if (body.size() > kP2168TransactionBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2168InputWriter writer;
  detail::P2168TransactionLegacyFields legacy;
  const auto legacy_status =
      detail::CopyP2168TransactionLegacyFields(cursor, writer, legacy);
  if (legacy_status != Status::Converted) return legacy_status;
  bool supported = legacy.has_slots ==
                   (legacy.request_id < -1 && legacy.request_id % 2 == 0);
  if (!cursor.boolean() || !cursor.valid()) return Status::Malformed;
  const auto variant = cursor.var32();
  if (!cursor.valid() || variant > 4) return Status::Malformed;
  writer.Var32(variant);
  if (!cursor.boolean() || !cursor.valid()) return Status::Malformed;
  const auto action_status =
      detail::CopyP2168TransactionActions(cursor, writer, resolvers, supported);
  if (action_status != Status::Converted) return action_status;
  P2168ActorInteraction interaction;
  if (variant == 2) {
    const auto tail_status =
        detail::CopyP2168UseItemTail(cursor, writer, resolvers, supported);
    if (tail_status != Status::Converted) return tail_status;
  } else if (variant >= 3) {
    auto start = cursor.offset();
    std::int32_t action = 0;
    if (variant == 3) {
      std::size_t offset = cursor.offset();
      const auto runtime_id = wire::readVarUInt<std::uint64_t>(body, offset);
      if (!runtime_id) return Status::Malformed;
      (void)cursor.take(offset - cursor.offset());
      interaction.runtime_id = *runtime_id;
      if (*runtime_id == 0) supported = false;
    }
    action = cursor.signed32();
    if (action < 0 || action > 1) {
      supported = false;
    }
    const auto slot = cursor.signed32();
    if (slot < 0 || slot > 8) supported = false;
    writer.Append(cursor.since(start));
    if (variant != 4) writer.Byte(0);
    if (!detail::CopyP2168TransactionItem(cursor, writer, resolvers.item,
                                          supported) ||
        !detail::CopyP2168FiniteFloats(cursor, writer, variant == 4 ? 3 : 6))
      return Status::Malformed;
    if (variant == 3) {
      interaction.action = action;
    } else {
      writer.Byte(0);
    }
  }
  if (!cursor.finished()) return Status::Malformed;
  if (!supported) return Status::Unsupported;
  if (writer.too_large()) return Status::TooLarge;
  output = writer.Release();
  if (observed_actor) *observed_actor = interaction;
  return Status::Converted;
}

[[nodiscard]] inline P2168TransactionStatus
ConvertP2168InventoryTransactionFrameToP2225(
    std::string_view frame, std::string& output,
    const P2168TransactionResolvers& resolvers = {},
    P2168ActorInteraction* observed_actor = nullptr) {
  using Status = P2168TransactionStatus;
  if (frame.size() > kP2168TransactionFrameBudget) return Status::TooLarge;
  std::size_t offset = 0;
  const auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
  if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 30)
    return Status::Malformed;
  std::string body;
  P2168ActorInteraction interaction;
  const auto status = ConvertP2168InventoryTransactionBodyToP2225(
      frame.substr(offset), body, resolvers, &interaction);
  if (status != Status::Converted) return status;
  std::string converted(frame.substr(0, offset));
  converted.append(body);
  if (converted.size() > kP2168TransactionFrameBudget) return Status::TooLarge;
  output = std::move(converted);
  if (observed_actor) *observed_actor = interaction;
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_INVENTORY_TRANSACTION_H_
