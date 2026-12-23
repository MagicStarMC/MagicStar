#pragma once

#include "MagicStar/PacketAdapters/P120/P671InventoryDisplay.h"
#include "MagicStar/PacketAdapters/P2225/P2225EquipmentReader.h"

namespace magicstar::packet_adapters {

// Only clientbound display. The caller must provide the announced runtime ID
// of this actor for the same connection and the paired display binding.
[[nodiscard]] inline P671InventoryStatus ConvertP2225EquipmentToP671(
    std::uint32_t packetId, std::string_view body, std::string& output,
    const P671InventoryDisplayBinding* binding, std::uint64_t announcedRuntimeId) {
    using Status = P671InventoryStatus;
    using Layout = detail::P2225EquipmentLayout;
    if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
    if ((packetId != 31 && packetId != 32) || !binding || announcedRuntimeId == 0)
        return Status::Unsupported;

    const bool held = packetId == 31;
    detail::P2225InventoryWriter writer;
    bool runtimeSeen = false;
    unsigned itemIndex = 0;
    const auto status = detail::VisitP2225Equipment(body, held ? Layout::HeldItem : Layout::Armor,
        [&](std::string_view field) {
            if (!runtimeSeen) {
                std::size_t used = 0;
                if (wire::readVarUInt<std::uint64_t>(field, used) != announcedRuntimeId ||
                    used != field.size())
                    writer.unsupported();
                runtimeSeen = true;
            } else {
                // The shared reader supplies three bytes: inventory slot,
                // hotbar slot, window. Initially only main-window equipment.
                if (static_cast<std::uint8_t>(field[0]) >= detail::kP671MainInventorySize ||
                    static_cast<std::uint8_t>(field[1]) >= 9U || field[2] != 0)
                    writer.unsupported();
            }
            writer.append(field);
            return Status::Converted;
        },
        [&](const P2225ItemInstanceNewView& item) {
            if (!held && itemIndex++ == 4) {
                // 671 transmits helmet, chestplate, leggings and boots only.
                // Do not drop an equipped modern body item.
                if (!detail::P671EmptyNativeStack(item)) writer.unsupported();
            } else {
                detail::WriteP671DisplayItem(item, *binding, writer);
            }
            return Status::Converted;
        });
    return status == Status::Converted ? writer.finish(output) : status;
}

}  // namespace magicstar::packet_adapters
