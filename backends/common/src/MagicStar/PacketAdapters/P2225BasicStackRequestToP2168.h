#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2168Inventory.h"
#include "MagicStar/PacketAdapters/P2168StackRequest.h"
#include "MagicStar/PacketAdapters/P2225Item.h"
#include "MagicStar/PacketAdapters/PreviewInventoryModel.h"

namespace magicstar::packet_adapters {
namespace detail {

class P2225BasicStackRequestReader {
 public:
  using Status = P2168InventoryStatus;

  explicit P2225BasicStackRequestReader(std::string_view input) : cursor_(input) {}

  Status ReadBatch() {
    const auto request_count = cursor_.var32();
    if (request_count > 100 || !cursor_.countFits(request_count, 9)) return Status::Malformed;
    for (std::uint32_t index = 0; index < request_count; ++index) {
      const auto status = ReadRequest();
      if (status != Status::Converted) return status;
    }
    return cursor_.finished() ? Status::Converted : Status::Malformed;
  }

  Status ReadRequest() {
    const auto request_id = cursor_.signed32();
    const auto action_count = cursor_.var32();
    if (request_id >= 0 || request_id % 2 == 0 || action_count == 0 || action_count > 100 ||
        !cursor_.countFits(action_count, 2)) return Status::Malformed;
    for (std::uint32_t index = 0; index < action_count; ++index) {
      const auto status = ReadAction();
      if (status != Status::Converted) return status;
    }
    return ReadFilters();
  }

  [[nodiscard]] std::size_t offset() const { return cursor_.offset(); }

 private:
  enum class Action : std::uint8_t {
    Take = 0,
    Place = 1,
    Swap = 2,
    Drop = 3,
    Destroy = 4,
    Consume = 5,
  };

  Status ReadFilters() {
    const auto filter_count = cursor_.var32();
    if (!cursor_.countFits(filter_count, 1) || cursor_.remaining() - filter_count < 4)
      return Status::Malformed;
    for (std::uint32_t index = 0; index < filter_count; ++index) {
      const auto filter = cursor_.slice();
      if (!cursor_.valid() || filter.size() > 1000) return Status::Malformed;
      if (offset() > kP2168StackRequestBodyLimit) return Status::TooLarge;
    }
    const auto origin_bytes = cursor_.take(4);
    if (!cursor_.valid()) return Status::Malformed;
    const auto origin = std::bit_cast<std::int32_t>(wire::little32(origin_bytes));
    if (origin < -1 || origin > 15) return Status::Malformed;
    return offset() <= kP2168StackRequestBodyLimit ? Status::Converted : Status::TooLarge;
  }

  Status ReadSlot() {
    const auto container = cursor_.byte();
    if (cursor_.boolean()) cursor_.take(4);
    // The slot index and signed stack handle are five fixed bytes.
    cursor_.take(5);
    if (!cursor_.valid() ||
        container > preview_inventory::LastSourceContainer(preview_wire::WireModel::P2225))
      return Status::Malformed;
    return container <= preview_inventory::kLastSharedContainer ? Status::Converted : Status::Unsupported;
  }

  Status ReadAction() {
    const auto variant = cursor_.var32();
    const auto selector = cursor_.byte();
    if (!cursor_.valid()) return Status::Malformed;
    if (variant > static_cast<std::uint8_t>(Action::Consume)) return Status::Unsupported;
    if (selector != variant) return Status::Malformed;

    const auto action = static_cast<Action>(selector);
    if (action != Action::Swap) {
      const auto amount = cursor_.byte();
      if (amount == 0 || amount > 64) return Status::Malformed;
    }
    const auto source = ReadSlot();
    if (source != Status::Converted) return source;
    if (action <= Action::Swap) return ReadSlot();
    if (action == Action::Drop) cursor_.boolean();
    return cursor_.valid() ? Status::Converted : Status::Malformed;
  }

  P2225InventoryCursor cursor_;
};

}  // namespace detail

// The six shared actions carry native inventory handles in the same layout.
// The backend retains authority over container membership and stack contents.
[[nodiscard]] inline P2168InventoryStatus ConvertP2225BasicStackRequestToP2168(
    std::string_view body, std::string& output) {
  using Status = P2168InventoryStatus;
  if (body.size() > kP2168StackRequestBodyLimit) return Status::TooLarge;
  detail::P2225BasicStackRequestReader reader(body);
  const auto status = reader.ReadBatch();
  if (status == Status::Converted) output = std::string(body);
  return status;
}

[[nodiscard]] inline P2168InventoryStatus ConvertP2225SingleBasicStackRequestPrefixToP2168(
    std::string_view input, std::size_t& consumed, std::string& output) {
  detail::P2225BasicStackRequestReader reader(input);
  const auto status = reader.ReadRequest();
  if (status == P2168InventoryStatus::Converted) {
    output = std::string(input.substr(0, reader.offset()));
    consumed = reader.offset();
  }
  return status;
}

}  // namespace magicstar::packet_adapters
