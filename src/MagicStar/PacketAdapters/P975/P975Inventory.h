#pragma once

#include "MagicStar/PacketAdapters/P975/P975Item.h"
#include "MagicStar/PacketAdapters/P2225/P2225EquipmentReader.h"

namespace magicstar::packet_adapters {
using P975InventoryStatus = P2225InventoryConversionStatus;
enum class P975InventoryPacket { Content, Slot, MobEquipment, ArmourEquipment };

namespace detail {
struct P2225InventorySource {
  static constexpr unsigned minimum_item_size = 8;
  static void slot_window(P2225InventoryCursor& cursor, P2225InventoryWriter& writer) { writer.var32(cursor.byte()); }
};
struct P975InventorySource {
  static constexpr unsigned minimum_item_size = 1;
  static void slot_window(P2225InventoryCursor& cursor, P2225InventoryWriter& writer) {
    auto window = cursor.var32();
    if (window > 255) writer.unsupported();
    char byte = static_cast<char>(window); writer.append(std::string_view(&byte, 1));
  }
};
template <typename Source, typename ReadItem, typename WriteItem>
P975InventoryStatus ConvertP975InventoryLayout(
    P975InventoryPacket packet, std::string_view body, std::string& output,
    ReadItem read_item, WriteItem write_item) {
  using Status = P975InventoryStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  P2225InventoryCursor cursor(body);
  P2225InventoryWriter writer;
  bool supported = true;
  auto item = [&]() {
    P2225ItemInstanceNewView parsed;
    if (!read_item(cursor, parsed)) return false;
    write_item(parsed, writer);
    return true;
  };
  auto var = [&]() { auto start = cursor.offset(); cursor.var32(); writer.append(cursor.since(start)); };
  auto container = [&]() {
    auto start = cursor.offset();
    auto id = cursor.byte();
    if (id > 66) supported = false;
    if (cursor.boolean()) cursor.take(4);
    writer.append(cursor.since(start));
  };
  switch (packet) {
  case P975InventoryPacket::Content: {
    var();
    auto count = cursor.var32();
    if (!cursor.countFits(count, Source::minimum_item_size)) return Status::Malformed;
    writer.var32(count);
    for (std::uint32_t index = 0; index < count; ++index) if (!item()) return Status::Malformed;
    container();
    if (!item()) return Status::Malformed;
    break;
  }
  case P975InventoryPacket::Slot: {
    Source::slot_window(cursor, writer);
    var();
    auto has_container = cursor.boolean();
    has_container ? writer.one() : writer.zero();
    if (has_container) container();
    auto storage = cursor.boolean();
    storage ? writer.one() : writer.zero();
    if (storage && !item()) return Status::Malformed;
    if (!item()) return Status::Malformed;
    break;
  }
  case P975InventoryPacket::MobEquipment:
  case P975InventoryPacket::ArmourEquipment: {
    auto end = cursor.offset();
    if (!wire::readVarUInt<std::uint64_t>(body, end)) return Status::Malformed;
    writer.append(cursor.take(end));
    unsigned count = packet == P975InventoryPacket::MobEquipment ? 1 : 5;
    for (unsigned index = 0; index < count; ++index) if (!item()) return Status::Malformed;
    if (packet == P975InventoryPacket::MobEquipment) writer.append(cursor.take(3));
    break;
  }
  default: return Status::Malformed;
  }
  return writer.finish(cursor, !supported, output);
}
} // namespace detail

[[nodiscard]] inline P975InventoryStatus ConvertP2225InventoryToP975(
    P975InventoryPacket packet, std::string_view body, std::string& output,
    const P975ItemResolvers& resolve = {}, std::uint64_t recipient = 0) {
  const auto remote = (packet == P975InventoryPacket::MobEquipment || packet == P975InventoryPacket::ArmourEquipment) &&
                      detail::IsRemoteEquipment(body, recipient);
  auto write = [&](const P2225ItemInstanceNewView& item, detail::P2225InventoryWriter& writer) {
    if (remote) {
      if (packet == P975InventoryPacket::MobEquipment)
        return detail::WriteP975DisplayItem<detail::P975NetworkItemEncoding>(item, writer, resolve);
      return detail::WriteP975DisplayItem<detail::P975LegacyItemEncoding>(item, writer, resolve);
    }
    if (packet == P975InventoryPacket::Content || packet == P975InventoryPacket::ArmourEquipment)
      detail::WriteP975Item<detail::P975LegacyItemEncoding>(item, writer, resolve);
    else detail::WriteP975Item<detail::P975NetworkItemEncoding>(item, writer, resolve);
  };
  return detail::ConvertP975InventoryLayout<detail::P2225InventorySource>(packet, body, output, ReadP2225ItemInstanceNew, write);
}
[[nodiscard]] inline P975InventoryStatus ConvertP975InventoryToP2225(
    P975InventoryPacket packet, std::string_view body, std::string& output,
    const P975ItemResolvers& resolve = {}) {
  auto read = [&](detail::P2225InventoryCursor& cursor, P2225ItemInstanceNewView& item) {
    return packet == P975InventoryPacket::Content || packet == P975InventoryPacket::ArmourEquipment
        ? detail::ReadP975LegacyItem(cursor, item) : detail::ReadP975NetworkItem(cursor, item);
  };
  auto write = [&](const P2225ItemInstanceNewView& item, detail::P2225InventoryWriter& writer) {
    detail::WriteP2225ItemFromP975(item, writer, resolve);
  };
  return detail::ConvertP975InventoryLayout<detail::P975InventorySource>(packet, body, output, read, write);
}
[[nodiscard]] inline P975InventoryStatus ConvertP975MobEquipmentFrameToP2225(
    std::string_view frame, std::string& output, const P975ItemResolvers& resolve = {}) {
  if (frame.size() > kP2225InventoryBodyBudget) return P975InventoryStatus::TooLarge;
  std::size_t offset = 0;
  auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
  if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 31) return P975InventoryStatus::Malformed;
  std::string body;
  auto status = ConvertP975InventoryToP2225(P975InventoryPacket::MobEquipment, frame.substr(offset), body, resolve);
  if (status != P975InventoryStatus::Converted) return status;
  std::string converted(frame.substr(0, offset)); converted.append(body);
  if (converted.size() > kP2225InventoryBodyBudget) return P975InventoryStatus::TooLarge;
  output.swap(converted);
  return status;
}
} // namespace magicstar::packet_adapters
