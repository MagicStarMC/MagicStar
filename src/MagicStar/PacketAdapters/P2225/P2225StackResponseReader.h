#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_STACK_RESPONSE_READER_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_STACK_RESPONSE_READER_H_

#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225ContainerNameReader.h"

namespace magicstar::packet_adapters::detail {

enum class P2225StackResponseRead { Valid, Malformed, Unsupported };
enum class StackResponseLayout { Classic, NestedOptional, Optional };

struct P2225StackResponseSlotView {
  std::string_view address_and_count_bytes;
  std::optional<std::string_view> stack_id_bytes;
  std::string_view custom_name_bytes;
  std::optional<std::string_view> filtered_name_bytes;
  std::string_view durability_bytes;
};

struct P2225StackResponseValidation {
  static P2225StackResponseRead CheckStatus(std::uint8_t status) {
    return status <= 67 ? P2225StackResponseRead::Valid
                        : P2225StackResponseRead::Unsupported;
  }
  static P2225StackResponseRead CheckContainer(std::uint8_t container) {
    // The common 2168 and 2193 enum ends at RecipeFurnaceItems (66).
    return container <= 66 ? P2225StackResponseRead::Valid
                           : P2225StackResponseRead::Unsupported;
  }
  void BeginBatch(std::uint32_t) const {}
  void Response(std::string_view, std::optional<std::uint32_t>) const {}
  void Container(const P2225FullContainerNameView&, std::uint32_t) const {}
  void Slot(const P2225StackResponseSlotView&) const {}
};

// Continue reading after an unsupported target value so an incomplete or
// invalid source takes precedence.
// Visitors borrow source bytes and must defer publishing until Valid.
template <class Visitor>
[[nodiscard]] P2225StackResponseRead ReadStackResponse(
    std::string_view body, StackResponseLayout layout, const Visitor& visitor) {
  using Result = P2225StackResponseRead;
  P2225InventoryCursor cursor(body);
  const bool classic = layout == StackResponseLayout::Classic;
  // Protocol 2168 has an outer optional around the list and the stack ID only.
  const auto present = [&] {
    return cursor.boolean() && (layout != StackResponseLayout::NestedOptional || cursor.boolean());
  };
  const auto response_count = cursor.var32();
  if (!cursor.countFits(response_count, classic ? 2 : 3)) return Result::Malformed;
  visitor.BeginBatch(response_count);
  bool supported = true;
  for (std::uint32_t response = 0; response < response_count; ++response) {
    const auto response_start = cursor.offset();
    const auto code = cursor.byte();
    const auto status = visitor.CheckStatus(code);
    if (status == Result::Malformed) return status;
    if (status == Result::Unsupported) supported = false;
    cursor.var32();
    const auto status_and_request_id = cursor.since(response_start);
    std::optional<std::uint32_t> container_count;
    if (classic ? code == 0 : present()) {
      container_count = cursor.var32();
      if (!cursor.countFits(*container_count, 3)) return Result::Malformed;
    }
    if (!cursor.valid()) return Result::Malformed;
    visitor.Response(status_and_request_id, container_count);
    for (std::uint32_t container = 0;
         container < container_count.value_or(0); ++container) {
      const auto name = ReadP2225FullContainerName(cursor);
      if (!name) return Result::Malformed;
      const auto container_status = visitor.CheckContainer(name->name);
      if (container_status == Result::Malformed) return container_status;
      if (container_status == Result::Unsupported) supported = false;
      const auto slot_count = cursor.var32();
      if (!cursor.countFits(slot_count, 7)) return Result::Malformed;
      visitor.Container(*name, slot_count);
      for (std::uint32_t index = 0; index < slot_count; ++index) {
        P2225StackResponseSlotView slot;
        slot.address_and_count_bytes = cursor.take(3);
        if (classic || present()) {
          const auto stack_id_start = cursor.offset();
          cursor.var32();
          const auto id = cursor.since(stack_id_start);
          if (!classic || id != std::string_view("\0", 1)) slot.stack_id_bytes = id;
        }
        const auto custom_name_start = cursor.offset();
        cursor.slice();
        slot.custom_name_bytes = cursor.since(custom_name_start);
        if (classic || cursor.boolean()) {
          const auto filtered_name_start = cursor.offset();
          cursor.slice();
          const auto name_bytes = cursor.since(filtered_name_start);
          if (!classic || name_bytes != std::string_view("\0", 1)) slot.filtered_name_bytes = name_bytes;
        }
        const auto durability_start = cursor.offset();
        const auto durability = cursor.signed32();
        if (!cursor.valid() ||
            durability < std::numeric_limits<std::int16_t>::min() ||
            durability > std::numeric_limits<std::int16_t>::max())
          return Result::Malformed;
        slot.durability_bytes = cursor.since(durability_start);
        visitor.Slot(slot);
      }
    }
  }
  if (!cursor.finished()) return Result::Malformed;
  return supported ? Result::Valid : Result::Unsupported;
}

template <class Visitor>
[[nodiscard]] P2225StackResponseRead ReadP2225StackResponse(
    std::string_view body, const Visitor& visitor) {
  return ReadStackResponse(body, StackResponseLayout::Optional, visitor);
}

}  // namespace magicstar::packet_adapters::detail

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_STACK_RESPONSE_READER_H_
