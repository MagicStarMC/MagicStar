#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_INVENTORY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_INVENTORY_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/Common/ItemIdentity.h"
#include "MagicStar/PacketAdapters/P2168/P2168Item.h"
#include "MagicStar/PacketAdapters/P2225/P2225EquipmentReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225InventoryContentReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225InventorySlotReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225StackResponseReader.h"

namespace magicstar::packet_adapters {

enum class P2168InventoryStatus { Converted, Malformed, Unsupported, TooLarge };
inline constexpr std::size_t kP2168InventoryBodyBudget = 8 * 1024 * 1024;
inline constexpr std::size_t kP2168EquipmentFrameBudget = 64 * 1024;

namespace detail {
class P2168InventoryWriter {
 public:
  void Append(std::string_view bytes) {
    if (too_large_ ||
        bytes.size() > kP2168InventoryBodyBudget - bytes_.size()) {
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
  std::string bytes_;
  bool too_large_ = false;
};

inline void AppendP2168InventoryItem(const P2225ItemInstanceNewView& item,
                                     P2168InventoryWriter& writer,
                                     const P2168ItemBinding& binding,
                                     bool& supported) {
  auto encoded = WriteP2168ItemInstanceNew(item, binding);
  if (encoded) {
    writer.Append(*encoded);
  } else {
    supported = false;
  }
}

inline bool CopyP2168RuntimeId(std::string_view input,
                               P2225InventoryCursor& cursor,
                               P2168InventoryWriter& writer) {
  std::size_t offset = cursor.offset();
  auto runtime_id = wire::readVarUInt<std::uint64_t>(input, offset);
  if (!runtime_id) return false;
  writer.Append(cursor.take(offset - cursor.offset()));
  return cursor.valid();
}

inline P2168InventoryStatus FinishP2168Inventory(
    P2168InventoryWriter& writer, bool supported, std::string& output) {
  if (!supported) return P2168InventoryStatus::Unsupported;
  if (writer.too_large()) return P2168InventoryStatus::TooLarge;
  output = writer.Release();
  return P2168InventoryStatus::Converted;
}

inline P2168InventoryStatus FinishP2168Inventory(
    const P2225InventoryCursor& cursor, P2168InventoryWriter& writer,
    bool supported, std::string& output) {
  if (!cursor.finished()) return P2168InventoryStatus::Malformed;
  return FinishP2168Inventory(writer, supported, output);
}

[[nodiscard]] inline P2168InventoryStatus ReadP2225InventorySlotForP2168(
    std::string_view body, P2225InventorySlotView& view) {
  using Status = P2168InventoryStatus;
  if (body.size() > kP2168InventoryBodyBudget) return Status::TooLarge;
  return ReadP2225InventorySlot(body, view) ? Status::Converted
                                           : Status::Malformed;
}

inline P2168InventoryStatus ConvertP2225EquipmentToP2168(
    std::string_view body, std::string& output, const P2168ItemBinding& binding,
    P2225EquipmentLayout layout, std::uint64_t recipient) {
  using Status = P2168InventoryStatus;
  if (body.size() > kP2168InventoryBodyBudget) return Status::TooLarge;
  P2168InventoryWriter writer;
  bool supported = true;
  const auto remote = IsRemoteEquipment(body, recipient);
  const auto status = VisitP2225Equipment(
      body, layout,
      [&](std::string_view bytes) {
        writer.Append(bytes);
        return Status::Converted;
      },
      [&](const P2225ItemInstanceNewView& item) {
        const auto encoded = WriteP2168ItemInstanceNew(item, binding);
        if (encoded) writer.Append(*encoded);
        else if (remote && item.item_id) writer.Append(kEmptyNetworkItem);
        else supported = false;
        return Status::Converted;
      });
  if (status != Status::Converted) return status;
  return FinishP2168Inventory(writer, supported, output);
}
}  // namespace detail

[[nodiscard]] inline P2168InventoryStatus P2225MobEquipmentToP2168(
    std::string_view body, std::string& output,
    const P2168ItemBinding& binding, std::uint64_t recipient = 0) {
  return detail::ConvertP2225EquipmentToP2168(
      body, output, binding, detail::P2225EquipmentLayout::HeldItem, recipient);
}

[[nodiscard]] inline P2168InventoryStatus P2225MobArmourEquipmentToP2168(
    std::string_view body, std::string& output,
    const P2168ItemBinding& binding, std::uint64_t recipient = 0) {
  return detail::ConvertP2225EquipmentToP2168(
      body, output, binding, detail::P2225EquipmentLayout::Armor, recipient);
}

[[nodiscard]] inline P2168InventoryStatus P2225InventoryContentToP2168(
    std::string_view body, std::string& output,
    const P2168ItemBinding& binding) {
  using Status = P2168InventoryStatus;
  if (body.size() > kP2168InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2168InventoryWriter writer;
  bool supported = true;
  const auto status = detail::VisitP2225InventoryContent(
      cursor,
      [&](std::uint32_t window, std::uint32_t count) {
        if (window > 255 && window < 0xffffff80U) supported = false;
        writer.Var32(detail::WidenP2225InventoryWindow(window));
        writer.Var32(count);
        return Status::Converted;
      },
      [&](const P2225ItemInstanceNewView& item) {
        detail::AppendP2168InventoryItem(item, writer, binding, supported);
        return Status::Converted;
      },
      [&](const P2225FullContainerNameView& container) {
        // RecipeFurnaceItems (66) ends the target container enum.
        if (container.name > 66) supported = false;
        writer.Append(container.raw_bytes);
        return Status::Converted;
      });
  if (status != Status::Converted) return status;
  return detail::FinishP2168Inventory(cursor, writer, supported, output);
}

[[nodiscard]] inline P2168InventoryStatus P2225InventorySlotToP2168(
    std::string_view body, std::string& output,
    const P2168ItemBinding& binding) {
  using Status = P2168InventoryStatus;
  P2225InventorySlotView view;
  const auto status = detail::ReadP2225InventorySlotForP2168(body, view);
  if (status != Status::Converted) return status;

  detail::P2168InventoryWriter writer;
  bool supported = !view.container || view.container->name <= 66;
  writer.Append(view.header_bytes);
  for (const auto& item : view.items()) {
    detail::AppendP2168InventoryItem(item, writer, binding, supported);
  }
  return detail::FinishP2168Inventory(writer, supported, output);
}

[[nodiscard]] inline P2168InventoryStatus P2225EmptyInventorySlotToP2168(
    std::string_view body, std::string& output) {
  using Status = P2168InventoryStatus;
  P2225InventorySlotView view;
  const auto status = detail::ReadP2225InventorySlotForP2168(body, view);
  if (status != Status::Converted) return status;
  const auto items = view.items();
  if (view.container || items.size() != 1 ||
      !detail::IsP2168EmptyItemInstance(items.front())) {
    return Status::Unsupported;
  }
  // Native source and target encode this complete empty sentinel identically.
  std::string converted(body);
  output = std::move(converted);
  return Status::Converted;
}

[[nodiscard]] inline P2168InventoryStatus P2225ItemStackResponseToP2168(
    std::string_view body, std::string& output) {
  if (body.size() > kP2168InventoryBodyBudget)
    return P2168InventoryStatus::TooLarge;
  detail::P2168InventoryWriter writer;
  struct Visitor : detail::P2225StackResponseValidation {
    explicit Visitor(detail::P2168InventoryWriter& target) : writer(target) {}

    detail::P2168InventoryWriter& writer;

    void BeginBatch(std::uint32_t count) const { writer.Var32(count); }

    void Response(std::string_view status_and_request_id,
                  std::optional<std::uint32_t> container_count) const {
      writer.Append(status_and_request_id);
      writer.Byte(1);
      writer.Byte(container_count.has_value());
      if (container_count) writer.Var32(*container_count);
    }

    void Container(const P2225FullContainerNameView& container,
                   std::uint32_t slot_count) const {
      writer.Append(container.raw_bytes);
      writer.Var32(slot_count);
    }

    void Slot(const detail::P2225StackResponseSlotView& slot) const {
      writer.Append(slot.address_and_count_bytes);
      writer.Byte(1);
      writer.Byte(slot.stack_id_bytes.has_value());
      if (slot.stack_id_bytes) writer.Append(*slot.stack_id_bytes);
      writer.Append(slot.custom_name_bytes);
      // Native 26.40 preserves redaction presence, including present-empty.
      writer.Byte(slot.filtered_name_bytes.has_value());
      if (slot.filtered_name_bytes) writer.Append(*slot.filtered_name_bytes);
      writer.Append(slot.durability_bytes);
    }
  };
  using Read = detail::P2225StackResponseRead;
  const auto read = detail::ReadP2225StackResponse(body, Visitor{writer});
  if (read == Read::Malformed) return P2168InventoryStatus::Malformed;
  if (read == Read::Unsupported) return P2168InventoryStatus::Unsupported;
  if (writer.too_large()) return P2168InventoryStatus::TooLarge;
  output = writer.Release();
  return P2168InventoryStatus::Converted;
}

// Access validates the advertised identity against the native numeric registry
// and checks its native block state against the claimed target projection.
[[nodiscard]] inline P2168InventoryStatus P2168MobEquipmentFrameToP2225(
    std::string_view frame, std::string& output,
    const P2168ItemAccess& access) {
  if (frame.size() > kP2168EquipmentFrameBudget)
    return P2168InventoryStatus::TooLarge;
  detail::P2225InventoryCursor cursor(frame);
  detail::P2168InventoryWriter writer;
  auto header = cursor.var32();
  if ((header & 0x3ffU) != 31 || (header >> 14) != 0)
    return P2168InventoryStatus::Malformed;
  writer.Var32(header);
  if (!detail::CopyP2168RuntimeId(frame, cursor, writer))
    return P2168InventoryStatus::Malformed;
  P2225ItemInstanceNewView item;
  if (!ReadP2225ItemInstanceNew(cursor, item))
    return P2168InventoryStatus::Malformed;
  auto suffix = cursor.take(3);
  if (!cursor.finished()) return P2168InventoryStatus::Malformed;
  auto encoded = detail::WriteP2225ItemInstanceNewFromP2168(item, access);
  if (!encoded) return P2168InventoryStatus::Unsupported;
  writer.Append(*encoded);
  writer.Append(suffix);
  auto converted = writer.Release();
  if (converted.size() > kP2168EquipmentFrameBudget)
    return P2168InventoryStatus::TooLarge;
  output = std::move(converted);
  return P2168InventoryStatus::Converted;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_INVENTORY_H_
