#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_ITEM_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_ITEM_H_

#include <bit>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters {
namespace detail {
class P2225InventoryCursor {
 public:
  explicit P2225InventoryCursor(std::string_view bytes) : bytes_(bytes) {}
  std::uint32_t var32() {
    if (!valid_) {
      return 0;
    }
    auto value = wire::readVarUInt<std::uint32_t>(bytes_, offset_);
    if (!value) {
      valid_ = false;
      return 0;
    }
    return *value;
  }
  std::int32_t signed32() {
    auto value = var32();
    return std::bit_cast<std::int32_t>((value >> 1) ^ (0U - (value & 1U)));
  }
  std::string_view take(std::size_t count) {
    if (!valid_ || count > remaining()) {
      valid_ = false;
      return {};
    }
    auto bytes = bytes_.substr(offset_, count);
    offset_ += count;
    return bytes;
  }
  std::uint8_t byte() {
    auto bytes = take(1);
    return bytes.empty() ? 0 : static_cast<std::uint8_t>(bytes[0]);
  }
  bool boolean() {
    auto value = byte();
    if (value > 1) {
      valid_ = false;
    }
    return value != 0;
  }
  std::string_view slice() {
    auto count = var32();
    return take(count);
  }
  bool countFits(std::uint32_t count, std::size_t minimum) const {
    return valid_ && count <= remaining() / minimum;
  }
  bool valid() const { return valid_; }
  bool finished() const { return valid_ && offset_ == bytes_.size(); }
  std::size_t offset() const { return offset_; }
  std::size_t remaining() const { return bytes_.size() - offset_; }
  std::string_view since(std::size_t start) const {
    return bytes_.substr(start, offset_ - start);
  }

 private:
  std::string_view bytes_;
  std::size_t offset_ = 0;
  bool valid_ = true;
};

}  // namespace detail

// All spans borrow the input buffer. User data remains opaque, including shield
// NBT.
struct P2225ItemInstanceNewView {
  std::int16_t item_id = 0;
  std::uint16_t count = 0;
  std::uint32_t metadata = 0;
  bool has_stack_network_id = false;
  std::int32_t stack_network_id = 0;
  std::uint32_t block_network_id = 0;
  std::string_view prefix_bytes;
  std::string_view count_bytes;
  std::string_view metadata_bytes;
  std::string_view stack_network_id_bytes;
  std::string_view block_network_id_bytes;
  std::string_view user_data;
  std::string_view user_data_bytes;
  std::string_view raw_bytes;
};

inline constexpr std::string_view kEmptyNetworkItem{"\0\0\0\0\0\0\0\0", 8};

struct P2225ItemView {
  std::int32_t item_id = 0;
  std::uint16_t count = 0;
  std::uint32_t metadata = 0;
  std::int32_t block_network_id = 0;
  std::string_view item_id_bytes;
  std::string_view count_and_metadata_bytes;
  std::string_view block_network_id_bytes;
  std::string_view user_data;
  std::string_view user_data_bytes;
  std::string_view raw_bytes;
};

struct P2225StackRequestItemView {
  std::uint32_t descriptor_variant = 0;
  std::uint8_t legacy_selector = 0;
  std::string_view identifier;
  std::int32_t metadata = 0;
  std::int16_t count = 0;
  std::uint32_t block_network_id = 0;
  std::string_view descriptor_bytes;
  std::string_view count_bytes;
  std::string_view block_network_id_bytes;
  std::string_view user_data;
  std::string_view user_data_bytes;
  std::string_view raw_bytes;
};

namespace detail {
inline std::uint16_t ReadP2225ItemFixed16(P2225InventoryCursor& cursor) {
  auto bytes = cursor.take(2);
  if (!cursor.valid()) {
    return 0;
  }
  return static_cast<std::uint16_t>(
      static_cast<std::uint8_t>(bytes[0]) |
      (static_cast<std::uint16_t>(static_cast<std::uint8_t>(bytes[1])) << 8));
}
}  // namespace detail

inline bool ReadP2225ItemInstanceNew(detail::P2225InventoryCursor& cursor,
                                     P2225ItemInstanceNewView& view) {
  P2225ItemInstanceNewView parsed;
  const auto begin = cursor.offset();
  parsed.item_id =
      std::bit_cast<std::int16_t>(detail::ReadP2225ItemFixed16(cursor));
  auto start = cursor.offset();
  parsed.count = detail::ReadP2225ItemFixed16(cursor);
  parsed.count_bytes = cursor.since(start);
  start = cursor.offset();
  parsed.metadata = cursor.var32();
  parsed.metadata_bytes = cursor.since(start);
  parsed.has_stack_network_id = cursor.boolean();
  parsed.prefix_bytes = cursor.since(begin);
  start = cursor.offset();
  if (parsed.has_stack_network_id) {
    parsed.stack_network_id = cursor.signed32();
  }
  parsed.stack_network_id_bytes = cursor.since(start);
  start = cursor.offset();
  parsed.block_network_id = cursor.var32();
  parsed.block_network_id_bytes = cursor.since(start);
  start = cursor.offset();
  parsed.user_data = cursor.slice();
  parsed.user_data_bytes = cursor.since(start);
  if (!cursor.valid()) {
    return false;
  }
  parsed.raw_bytes = cursor.since(begin);
  view = parsed;
  return true;
}

enum class CatalogWire { Classic, Grouped };

inline bool ReadP2225Item(detail::P2225InventoryCursor& cursor, P2225ItemView& view,
                          CatalogWire format = CatalogWire::Grouped) {
  P2225ItemView parsed;
  const auto begin = cursor.offset();
  parsed.item_id = cursor.signed32();
  parsed.item_id_bytes = cursor.since(begin);
  if (format == CatalogWire::Classic && !parsed.item_id) {
    parsed.raw_bytes = parsed.item_id_bytes;
    view = parsed;
    return cursor.valid();
  }
  auto start = cursor.offset();
  parsed.count = detail::ReadP2225ItemFixed16(cursor);
  parsed.metadata = cursor.var32();
  parsed.count_and_metadata_bytes = cursor.since(start);
  start = cursor.offset();
  parsed.block_network_id = cursor.signed32();
  parsed.block_network_id_bytes = cursor.since(start);
  start = cursor.offset();
  parsed.user_data = cursor.slice();
  parsed.user_data_bytes = cursor.since(start);
  if (!cursor.valid()) {
    return false;
  }
  parsed.raw_bytes = cursor.since(begin);
  view = parsed;
  return true;
}

inline bool ReadP2225StackRequestItem(detail::P2225InventoryCursor& cursor,
                                      P2225StackRequestItemView& view) {
  P2225StackRequestItemView parsed;
  const auto begin = cursor.offset();
  parsed.descriptor_variant = cursor.var32();
  parsed.legacy_selector = cursor.byte();
  if (!cursor.valid() || parsed.descriptor_variant > 1 ||
      parsed.legacy_selector != parsed.descriptor_variant) {
    return false;
  }
  if (parsed.descriptor_variant == 1) {
    parsed.identifier = cursor.slice();
    parsed.metadata = cursor.signed32();
  }
  parsed.descriptor_bytes = cursor.since(begin);
  auto start = cursor.offset();
  parsed.count =
      std::bit_cast<std::int16_t>(detail::ReadP2225ItemFixed16(cursor));
  parsed.count_bytes = cursor.since(start);
  start = cursor.offset();
  parsed.block_network_id = cursor.var32();
  parsed.block_network_id_bytes = cursor.since(start);
  start = cursor.offset();
  parsed.user_data = cursor.slice();
  parsed.user_data_bytes = cursor.since(start);
  if (!cursor.valid()) {
    return false;
  }
  parsed.raw_bytes = cursor.since(begin);
  view = parsed;
  return true;
}
}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_ITEM_H_
