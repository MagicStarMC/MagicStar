#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2168StackRequest.h"
#include "MagicStar/PacketAdapters/P2225ItemToP2193.h"
#include "MagicStar/PacketAdapters/PreviewInventoryModel.h"

namespace magicstar::packet_adapters {
namespace detail {

class P2225StackRequestToP2193Reader {
 public:
  using Status = P2193InventoryStatus;

  P2225StackRequestToP2193Reader(std::string_view input, const P2225ToP2193ItemAccess& access)
      : cursor_(input), access_(access) {}

  Status ReadBatch() {
    const auto count = cursor_.var32();
    if (count > 100 || !cursor_.countFits(count, 9)) return Status::Malformed;
    converted_.append(cursor_.since(0));
    for (std::uint32_t index = 0; index < count; ++index) {
      const auto status = ReadRequest();
      if (status != Status::Converted) return status;
    }
    return cursor_.finished() ? Status::Converted : Status::Malformed;
  }

  Status ReadRequest() {
    auto start = cursor_.offset();
    const auto request_id = cursor_.signed32();
    const auto action_count = cursor_.var32();
    if (request_id >= 0 || request_id % 2 == 0 || action_count == 0 || action_count > 100 ||
        !cursor_.countFits(action_count, 2)) return Status::Malformed;
    const auto request_header = Append(cursor_.since(start));
    if (request_header != Status::Converted) return request_header;
    for (std::uint32_t index = 0; index < action_count; ++index) {
      const auto status = ReadAction();
      if (status != Status::Converted) return status;
    }

    start = cursor_.offset();
    const auto filters = cursor_.var32();
    if (!cursor_.countFits(filters, 1) || cursor_.remaining() - filters < 4)
      return Status::Malformed;
    for (std::uint32_t index = 0; index < filters; ++index) {
      const auto filter = cursor_.slice();
      if (!cursor_.valid() || filter.size() > 1000) return Status::Malformed;
      if (offset() > kP2168StackRequestBodyLimit) return Status::TooLarge;
    }
    const auto origin_bytes = cursor_.take(4);
    if (!cursor_.valid()) return Status::Malformed;
    const auto origin = std::bit_cast<std::int32_t>(wire::little32(origin_bytes));
    if (origin < -1 || origin > 15) return Status::Malformed;
    return Append(cursor_.since(start));
  }

  [[nodiscard]] std::size_t offset() const { return cursor_.offset(); }
  void Publish(std::string& output) { output.swap(converted_); }

 private:
  Status CheckBudget(std::size_t extra = 0) const {
    if (!cursor_.valid()) return Status::Malformed;
    if (offset() > kP2168StackRequestBodyLimit ||
        extra > kP2168StackRequestBodyLimit - converted_.size()) return Status::TooLarge;
    return Status::Converted;
  }

  Status Append(std::string_view bytes) {
    const auto status = CheckBudget(bytes.size());
    if (status == Status::Converted) converted_.append(bytes);
    return status;
  }

  Status ReadSlot() {
    const auto container = cursor_.byte();
    const auto has_dynamic_id = cursor_.boolean();
    if (has_dynamic_id) cursor_.take(4);
    // Slot index and signed stack network ID occupy five fixed bytes.
    cursor_.take(5);
    if (!cursor_.valid() ||
        container > preview_inventory::LastSourceContainer(preview_wire::WireModel::P2225))
      return Status::Malformed;
    if (container > preview_inventory::kLastSharedContainer) return Status::Unsupported;
    return Status::Converted;
  }

  Status ReadSlots(std::size_t count) {
    for (std::size_t index = 0; index < count; ++index) {
      const auto status = ReadSlot();
      if (status != Status::Converted) return status;
    }
    return Status::Converted;
  }

  Status ReadIngredients() {
    const auto count = cursor_.var32();
    if (!cursor_.countFits(count, 4)) return Status::Malformed;
    for (std::uint32_t index = 0; index < count; ++index) {
      const auto variant = cursor_.var32();
      const auto selector = cursor_.byte();
      if (!cursor_.valid()) return Status::Malformed;
      if (variant > 3) return Status::Unsupported;
      if (selector != variant) return Status::Malformed;
      const auto name = variant == 0 ? std::string_view{} : cursor_.slice();
      // A wildcard aux is part of recipe matching. Only the name is registry-bound.
      if (variant == 1) cursor_.signed32();
      if (variant == 2) cursor_.take(2);
      cursor_.take(2);
      const auto status = CheckBudget();
      if (status != Status::Converted) return status;
      if (variant == 1 && !access_.binding.FindBackendItemId(name)) return Status::Unsupported;
    }
    return Status::Converted;
  }

  Status ReadResults() {
    const auto start = offset();
    const auto count = cursor_.var32();
    if (count == 0 || !cursor_.countFits(count, 6)) return Status::Malformed;
    const auto header = Append(cursor_.since(start));
    if (header != Status::Converted) return header;
    for (std::uint32_t index = 0; index < count; ++index) {
      auto descriptor = cursor_;
      const auto variant = descriptor.var32();
      const auto selector = descriptor.byte();
      if (!descriptor.valid() || selector != variant) return Status::Malformed;
      if (variant > 1) return Status::Unsupported;
      P2225StackRequestItemView item;
      if (!ReadP2225StackRequestItem(cursor_, item) || item.count < 1 || item.count > 64)
        return Status::Malformed;
      const auto input_budget = CheckBudget();
      if (input_budget != Status::Converted) return input_budget;
      if (item.identifier.empty() || item.identifier == "minecraft:air") return Status::Unsupported;
      const auto backend_id = access_.binding.FindBackendItemId(item.identifier);
      if (!backend_id) return Status::Unsupported;
      const auto backend_block = ResolveP2193ItemBlockForClientClaim(
          *backend_id, static_cast<std::uint32_t>(item.metadata), item.block_network_id, access_);
      if (!backend_block) return Status::Unsupported;

      std::string block_bytes;
      wire::appendVarUInt32(block_bytes, *backend_block);
      const auto output_budget = CheckBudget(item.descriptor_bytes.size() + item.count_bytes.size() +
                                             block_bytes.size() + item.user_data_bytes.size());
      if (output_budget != Status::Converted) return output_budget;
      converted_.append(item.descriptor_bytes);
      converted_.append(item.count_bytes);
      converted_.append(block_bytes);
      converted_.append(item.user_data_bytes);
    }
    const auto crafts = offset();
    if (cursor_.byte() == 0) return Status::Malformed;
    return Append(cursor_.since(crafts));
  }

  Status ReadAction() {
    const auto start = offset();
    const auto variant = cursor_.var32();
    const auto selector = cursor_.byte();
    if (!cursor_.valid()) return Status::Malformed;
    if (variant > 18) return Status::Unsupported;
    if (selector != (variant < 7 ? variant : variant + 2)) return Status::Malformed;

    // CraftReserved has no 2193 equivalent. The two actions after it move down one slot.
    if (selector == 18) return Status::Unsupported;
    if (selector >= 19) {
      const char header[] = {static_cast<char>(variant - 1), static_cast<char>(selector - 1)};
      const auto status = Append(std::string_view(header, sizeof(header)));
      if (status != Status::Converted || selector == 19) return status;
      return ReadResults();
    }

    if (selector <= 5 && selector != 2) {
      const auto amount = cursor_.byte();
      if (amount == 0 || amount > 64) return Status::Malformed;
    }
    if (selector <= 5) {
      const auto status = ReadSlots(selector <= 2 ? 2 : 1);
      if (status != Status::Converted) return status;
      if (selector == 3) cursor_.boolean();
    }
    switch (selector) {
      case 6:
        cursor_.take(1);
        break;
      case 10: {
        const auto primary = cursor_.signed32();
        const auto secondary = cursor_.signed32();
        if (primary < 0 || primary > 38 || secondary < 0 || secondary > 38)
          return Status::Malformed;
        break;
      }
      case 11:
        cursor_.signed32();
        cursor_.signed32();
        cursor_.take(4);
        break;
      case 12:
      case 13:
      case 14: {
        const auto handle = cursor_.var32();
        if (cursor_.byte() == 0 || (selector == 14 && handle == 0)) return Status::Malformed;
        if (selector == 13) {
          const auto status = ReadIngredients();
          if (status != Status::Converted) return status;
        }
        break;
      }
      case 15:
        cursor_.var32();
        cursor_.take(4);
        break;
      case 16:
        cursor_.take(4);
        if (cursor_.byte() == 0 || cursor_.signed32() < 0) return Status::Malformed;
        break;
      case 17:
        cursor_.slice();
        if (cursor_.byte() == 0) return Status::Malformed;
        break;
      default:
        break;
    }
    return Append(cursor_.since(start));
  }

  P2225InventoryCursor cursor_;
  const P2225ToP2193ItemAccess& access_;
  std::string converted_;
};

}  // namespace detail

[[nodiscard]] inline P2193InventoryStatus ConvertP2225StackRequestToP2193(
    std::string_view body, std::string& output, const P2225ToP2193ItemAccess& access) {
  using Status = P2193InventoryStatus;
  if (body.size() > kP2168StackRequestBodyLimit) return Status::TooLarge;
  detail::P2225StackRequestToP2193Reader reader(body, access);
  const auto status = reader.ReadBatch();
  if (status == Status::Converted) reader.Publish(output);
  return status;
}

[[nodiscard]] inline P2193InventoryStatus ConvertP2225SingleStackRequestPrefixToP2193(
    std::string_view input, std::size_t& consumed, std::string& output,
    const P2225ToP2193ItemAccess& access) {
  detail::P2225StackRequestToP2193Reader reader(input, access);
  const auto status = reader.ReadRequest();
  if (status == P2193InventoryStatus::Converted) {
    consumed = reader.offset();
    reader.Publish(output);
  }
  return status;
}

}  // namespace magicstar::packet_adapters
