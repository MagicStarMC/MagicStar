#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_STACK_REQUEST_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_STACK_REQUEST_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/Common/InventoryFeedbackObservation.h"
#include "MagicStar/PacketAdapters/P2168/P2168Item.h"

namespace magicstar::packet_adapters {

using P2168StackRequestItemResolver = P2168NamedItemResolver;

enum class P2168StackRequestStatus {
  Converted,
  Malformed,
  Unsupported,
  TooLarge,
};

struct P2168StackRequestDiagnostics {
  std::size_t request_index = 0;
  std::size_t action_index = 0;
  std::size_t item_index = 0;
  std::size_t input_offset = 0;
  std::string_view reason;
};

inline constexpr std::size_t kP2168StackRequestFrameLimit = 64 * 1024;
inline constexpr std::size_t kP2168StackRequestBodyLimit =
    kP2168StackRequestFrameLimit - 3;

namespace detail {

template <class Binding, auto ProjectBlock>
class StackRequestToP2225Reader {
 public:
  StackRequestToP2225Reader(std::string_view bytes, const Binding* binding,
                            P2168NamedItemResolver named, std::uint8_t last_container = 255,
                            InventoryRequestObservation* observation = nullptr)
      : cursor_(bytes), binding_(binding), resolve_name_(named),
        last_container_(last_container), observation_(observation) {}

  bool Requests() {
    auto count = Count(7);
    for (std::uint32_t i = 0; i < count && Good(); ++i) {
      diagnostics_.request_index = i;
      Request();
    }
    if (Good() && !cursor_.finished()) {
      Fail(P2168StackRequestStatus::Malformed, "trailing_bytes");
    }
    return Good();
  }

  bool Request() {
    if (!Good()) return false;
    const auto start = offset();
    const auto request_id = cursor_.signed32();
    Append(cursor_.since(start));
    auto action_count = Count(2);
    for (std::uint32_t i = 0; i < action_count && Good(); ++i) {
      diagnostics_.action_index = i;
      Action();
    }
    auto filter_count = Count(1);
    for (std::uint32_t i = 0; i < filter_count && Good(); ++i) {
      Slice();
    }
    Fixed(4);
    if (!Good()) return false;
    if (observation_) observation_->Record(request_id);
    return true;
  }

  std::uint32_t Count(std::size_t minimum) {
    auto count = Var32();
    if (!cursor_.countFits(count, minimum)) {
      Fail(P2168StackRequestStatus::Malformed, "count_exceeds_remaining");
    }
    return count;
  }

  bool Good() const {
    return status_ == P2168StackRequestStatus::Converted && cursor_.valid();
  }
  std::size_t offset() const { return cursor_.offset(); }
  std::string& output() { return output_; }
  P2168StackRequestStatus status() const {
    return cursor_.valid() ? status_ : P2168StackRequestStatus::Malformed;
  }
  P2168StackRequestDiagnostics diagnostics() const {
    auto diagnostics = diagnostics_;
    diagnostics.input_offset = offset();
    if (!cursor_.valid()) {
      diagnostics.reason = "invalid_wire_value";
    }
    return diagnostics;
  }

 private:
  void Fail(P2168StackRequestStatus status, std::string_view reason) {
    if (status_ == P2168StackRequestStatus::Converted) {
      status_ = status;
      diagnostics_.reason = reason;
    }
  }
  void Append(std::string_view bytes) {
    if (!Good()) {
      return;
    }
    if (bytes.size() > kP2168StackRequestBodyLimit - output_.size()) {
      Fail(P2168StackRequestStatus::TooLarge, "output_budget");
      return;
    }
    output_.append(bytes);
  }
  void AppendVar32(std::uint32_t value) {
    std::string encoded;
    wire::appendVarUInt32(encoded, value);
    Append(encoded);
  }
  std::uint32_t Var32() {
    if (!Good()) {
      return 0;
    }
    auto start = offset();
    auto value = cursor_.var32();
    Append(cursor_.since(start));
    return value;
  }
  void Fixed(std::size_t count) {
    if (Good()) {
      Append(cursor_.take(count));
    }
  }
  void Slice() {
    auto count = Var32();
    Fixed(count);
  }
  void Boolean() {
    if (!Good()) {
      return;
    }
    auto start = offset();
    cursor_.boolean();
    Append(cursor_.since(start));
  }
  void Slot() {
    if (!Good()) return;
    const auto container_start = offset();
    const auto container = cursor_.byte();
    if (container > last_container_) {
      Fail(P2168StackRequestStatus::Unsupported, "unknown_slot_container");
      return;
    }
    Append(cursor_.since(container_start));
    if (!Good()) {
      return;
    }
    auto start = offset();
    auto dynamic = cursor_.boolean();
    Append(cursor_.since(start));
    if (dynamic) {
      Fixed(4);
    }
    // Slot stack network IDs are fixed int32, independently of request IDs.
    Fixed(5);
  }
  void Ingredient() {
    auto variant = Var32();
    if (!Good()) {
      return;
    }
    auto start = offset();
    auto selector = cursor_.byte();
    Append(cursor_.since(start));
    if (!Good()) {
      return;
    }
    if (variant > 3) {
      Fail(P2168StackRequestStatus::Unsupported, "unknown_ingredient_variant");
      return;
    }
    if (selector != variant) {
      Fail(P2168StackRequestStatus::Malformed, "ingredient_selector_mismatch");
      return;
    }
    std::string_view item_name;
    switch (variant) {
      case 0:
        break;
      case 1: {
        const auto descriptor_start = offset();
        item_name = cursor_.slice();
        (void)cursor_.var32();
        Append(cursor_.since(descriptor_start));
        break;
      }
      case 2:
        Slice();
        Fixed(2);
        break;
      case 3:
        Slice();
        break;
    }
    Fixed(2);
    // Wildcard metadata describes a recipe match, not a concrete item.
    if (Good() && variant == 1 &&
        (!binding_ || !binding_->ContainsName(item_name))) {
      Fail(P2168StackRequestStatus::Unsupported,
           "unadvertised_ingredient_name");
    }
  }
  void ResultItem() {
    P2225StackRequestItemView item;
    if (!ReadP2225StackRequestItem(cursor_, item)) {
      Fail(P2168StackRequestStatus::Malformed, "invalid_result_item");
      return;
    }
    // Decode the whole item before rejecting unsupported empty descriptors.
    if (item.descriptor_variant == 0 || item.identifier.empty() ||
        item.identifier == "minecraft:air") {
      Fail(P2168StackRequestStatus::Unsupported, "empty_result_descriptor");
      return;
    }
    if (!binding_ || !binding_->ContainsName(item.identifier)) {
      Fail(P2168StackRequestStatus::Unsupported, "unadvertised_result_name");
      return;
    }
    if (!resolve_name_) {
      Fail(P2168StackRequestStatus::Unsupported, "missing_item_resolver");
      return;
    }
    auto identity = resolve_name_(item.identifier,
                                  static_cast<std::uint32_t>(item.metadata));
    if (!identity || identity->identifier != item.identifier) {
      Fail(P2168StackRequestStatus::Unsupported, "unresolved_result_identity");
      return;
    }
    auto target =
        identity->blockNetworkId == 0
            ? std::optional<std::uint32_t>(0)
            : ProjectBlock(identity->blockNetworkId);
    if (!target || *target != item.block_network_id) {
      Fail(P2168StackRequestStatus::Unsupported, "result_block_projection");
      return;
    }
    Append(item.descriptor_bytes);
    Append(item.count_bytes);
    AppendVar32(identity->blockNetworkId);
    Append(item.user_data_bytes);
  }
  void Action() {
    auto variant = cursor_.var32();
    auto selector = cursor_.byte();
    if (!Good()) {
      return;
    }
    if (variant > 17) {
      Fail(P2168StackRequestStatus::Unsupported, "unknown_action_variant");
      return;
    }
    auto action = variant < 7 ? variant : variant + 2;
    if (selector != action) {
      Fail(P2168StackRequestStatus::Malformed, "action_selector_mismatch");
      return;
    }
    // Native CraftReserved inserts both a variant and a legacy action ID.
    auto native_action = action >= 18 ? action + 1 : action;
    AppendVar32(action >= 18 ? variant + 1 : variant);
    const char native_selector = static_cast<char>(native_action);
    Append(std::string_view(&native_selector, 1));
    switch (action) {
      case 0:
      case 1:
        Fixed(1);
        Slot();
        Slot();
        break;
      case 2:
        Slot();
        Slot();
        break;
      case 3:
        Fixed(1);
        Slot();
        Boolean();
        break;
      case 4:
      case 5:
        Fixed(1);
        Slot();
        break;
      case 6:
        Fixed(1);
        break;
      case 9:
      case 18:
        break;
      case 10:
        Var32();
        Var32();
        break;
      case 11:
        Var32();
        Var32();
        Fixed(4);
        break;
      case 12:
      case 14:
        Var32();
        Fixed(1);
        break;
      case 13: {
        Var32();
        Fixed(1);
        auto count = Count(4);
        for (std::uint32_t i = 0; i < count && Good(); ++i) {
          diagnostics_.item_index = i;
          Ingredient();
        }
        break;
      }
      case 15:
        Var32();
        Fixed(4);
        break;
      case 16:
        Fixed(5);
        Var32();
        break;
      case 17:
        Slice();
        Fixed(1);
        break;
      case 19: {
        auto count = Count(6);
        for (std::uint32_t i = 0; i < count && Good(); ++i) {
          diagnostics_.item_index = i;
          ResultItem();
        }
        Fixed(1);
        break;
      }
    }
  }

  P2225InventoryCursor cursor_;
  const Binding* binding_;
  P2168NamedItemResolver resolve_name_;
  std::uint8_t last_container_;
  InventoryRequestObservation* observation_;
  std::string output_;
  P2168StackRequestStatus status_ = P2168StackRequestStatus::Converted;
  P2168StackRequestDiagnostics diagnostics_;
};

using P2168StackRequestReader =
    StackRequestToP2225Reader<P2168ItemBinding, ProjectP2225BlockNetworkIdToP2168>;

}  // namespace detail

// Publication is transactional, including when the input borrows output
// storage.
inline P2168StackRequestStatus ConvertP2168SingleItemStackRequestPrefixToP2225(
    std::string_view body, std::size_t& consumed, std::string& output,
    const P2168ItemAccess& access, InventoryRequestObservation* observation = nullptr) {
  detail::P2168StackRequestReader reader(body, access.binding, access.named, 255, observation);
  if (!reader.Request()) {
    return reader.status();
  }
  if (reader.offset() > kP2168StackRequestBodyLimit) {
    return P2168StackRequestStatus::TooLarge;
  }
  consumed = reader.offset();
  output = std::move(reader.output());
  return P2168StackRequestStatus::Converted;
}

inline P2168StackRequestStatus ConvertP2168ItemStackRequestBodyToP2225(
    std::string_view body, std::string& output, const P2168ItemAccess& access,
    P2168StackRequestDiagnostics* diagnostics = nullptr,
    InventoryRequestObservation* observation = nullptr) {
  if (body.size() > kP2168StackRequestBodyLimit) {
    if (diagnostics) {
      *diagnostics = {};
      diagnostics->reason = "input_budget";
    }
    return P2168StackRequestStatus::TooLarge;
  }
  detail::P2168StackRequestReader reader(body, access.binding, access.named, 255, observation);
  const auto converted = reader.Requests();
  if (diagnostics) {
    *diagnostics = reader.diagnostics();
  }
  if (!converted) {
    return reader.status();
  }
  output = std::move(reader.output());
  return P2168StackRequestStatus::Converted;
}

inline P2168StackRequestStatus ConvertP2168ItemStackRequestFrameToP2225(
    std::string_view frame, std::string& output, const P2168ItemAccess& access,
    P2168StackRequestDiagnostics* diagnostics = nullptr,
    InventoryRequestObservation* observation = nullptr) {
  if (frame.size() > kP2168StackRequestFrameLimit) {
    if (diagnostics) {
      *diagnostics = {};
      diagnostics->reason = "input_budget";
    }
    return P2168StackRequestStatus::TooLarge;
  }
  std::size_t offset = 0;
  auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
  if (!header || *header > 0x3fff || (*header & 0x3ff) != 147) {
    if (diagnostics) {
      *diagnostics = {};
      diagnostics->reason = "invalid_packet_header";
    }
    return P2168StackRequestStatus::Malformed;
  }
  std::string converted;
  auto status = ConvertP2168ItemStackRequestBodyToP2225(
      frame.substr(offset), converted, access, diagnostics, observation);
  if (diagnostics) {
    diagnostics->input_offset += offset;
  }
  if (status != P2168StackRequestStatus::Converted) {
    return status;
  }
  std::string rebuilt(frame.substr(0, offset));
  rebuilt.append(converted);
  output = std::move(rebuilt);
  return P2168StackRequestStatus::Converted;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_STACK_REQUEST_H_
