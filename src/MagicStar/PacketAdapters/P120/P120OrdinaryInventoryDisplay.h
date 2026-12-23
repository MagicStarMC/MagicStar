#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"

namespace magicstar::packet_adapters::detail {

inline constexpr std::uint32_t kP120OrdinaryMainInventorySize = 36;
inline constexpr std::string_view kP120OrdinaryStackExtra("\0\0\0\0\0\0\0\0\0\0", 10);

[[nodiscard]] inline bool IsP120OrdinaryMainInventoryContainer(const P2225FullContainerNameView& container) {
    // These modern FullContainerName IDs are static main-inventory aliases.
    return !container.dynamic_id && (container.name == 12 || container.name == 29);
}

[[nodiscard]] inline bool IsP120NullStack(const P2225ItemInstanceNewView& stack) {
    return stack.item_id == 0 && stack.count == 0 && stack.metadata == 0 &&
           !stack.has_stack_network_id && stack.block_network_id == 0 && stack.user_data.empty();
}

template <class Profile>
inline void WriteP120OrdinaryInventoryStack(
    const P2225ItemInstanceNewView& stack, const typename Profile::Binding& binding,
    P2225InventoryWriter& writer) {
    if (stack.item_id == 0) {
        if (IsP120NullStack(stack)) writer.zero();
        else writer.unsupported();
        return;
    }
    const auto itemId = binding.targetId(stack.item_id);
    // The old wrapper understands this ordinary extra-data shape. Shields
    // need a distinct trailing field. No lossy metadata or NBT projection.
    if (!itemId || *itemId == Profile::ShieldId ||
        stack.count == 0 || stack.metadata != 0 || stack.user_data != kP120OrdinaryStackExtra ||
        (stack.has_stack_network_id && stack.stack_network_id <= 0)) {
        writer.unsupported();
        return;
    }
    const auto blockId = stack.block_network_id == 0 ? std::optional{0U}
        : Profile::ProjectBlock(stack.block_network_id); // Never reuse a different version's target ID.
    if (!blockId) {
        writer.unsupported();
        return;
    }
    const auto zigzag = [&writer](std::uint32_t bits) {
        writer.var32((bits << 1) ^ (0U - (bits >> 31)));
    };
    zigzag(static_cast<std::uint32_t>(*itemId));
    writer.append(stack.count_bytes);
    writer.append(stack.metadata_bytes);
    if (stack.has_stack_network_id) writer.one();
    else writer.zero();
    writer.append(stack.stack_network_id_bytes);
    zigzag(*blockId);
    writer.append(stack.user_data_bytes);
}

// Shared wire grammar only for individually verified legacy display profiles.
template <class Profile>
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP120OrdinaryInventoryContent(
    std::string_view body, std::string& output, const typename Profile::Binding* binding) {
    using Status = P2225InventoryConversionStatus;
    if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
    if (!binding) return Status::Unsupported;

    P2225InventoryCursor cursor(body);
    P2225InventoryWriter writer;
    std::uint32_t remainingSlots = 0;
    const auto status = VisitP2225InventoryContent(
        cursor,
        [&](std::uint32_t window, std::uint32_t count) {
            if (window != 0 || count != kP120OrdinaryMainInventorySize) return Status::Unsupported;
            writer.var32(window);
            writer.var32(count);
            remainingSlots = count;
            return Status::Converted;
        },
        [&](const P2225ItemInstanceNewView& stack) {
            if (remainingSlots != 0) {
                --remainingSlots;
                WriteP120OrdinaryInventoryStack<Profile>(stack, *binding, writer);
            } else if (!IsP120NullStack(stack)) {
                writer.unsupported(); // These verified legacy payloads have no modern storage item.
            }
            return Status::Converted;
        },
        [&](const P2225FullContainerNameView& container) {
            if (!IsP120OrdinaryMainInventoryContainer(container)) writer.unsupported();
            return Status::Converted;
        });
    return status == Status::Converted ? writer.finish(cursor, false, output) : status;
}

// The caller must already have delivered a full compatible main snapshot.
template <class Profile>
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP120OrdinaryInventorySlot(
    std::string_view body, std::string& output, const typename Profile::Binding* binding) {
    using Status = P2225InventoryConversionStatus;
    if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
    if (!binding) return Status::Unsupported;

    P2225InventorySlotView slot;
    if (!ReadP2225InventorySlot(body, slot)) return Status::Malformed;
    P2225InventoryCursor header(slot.header_bytes);
    header.byte();
    const auto index = header.var32();
    const auto items = slot.items();
    if (slot.window_id != 0 || index >= kP120OrdinaryMainInventorySize ||
        (slot.container && !IsP120OrdinaryMainInventoryContainer(*slot.container)) ||
        (items.size() == 2 && !IsP120NullStack(items.front())))
        return Status::Unsupported;

    P2225InventoryWriter writer;
    writer.var32(slot.window_id); // Native byte to old VarUInt32.
    writer.var32(index);
    WriteP120OrdinaryInventoryStack<Profile>(items.back(), *binding, writer);
    return writer.finish(output);
}

// #31 self held equipment, or #32 self armor. No ingress or other actor
// inference. The caller supplies that generation's announced self runtime ID.
template <class Profile>
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP120OrdinaryEquipment(
    std::uint32_t packetId, std::string_view body, std::string& output,
    const typename Profile::Binding* binding, std::uint64_t announcedRuntimeId) {
    using Status = P2225InventoryConversionStatus;
    using Layout = P2225EquipmentLayout;
    if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
    if ((packetId != 31 && packetId != 32) || !binding || announcedRuntimeId == 0)
        return Status::Unsupported;

    const bool held = packetId == 31;
    P2225InventoryWriter writer;
    bool runtimeSeen = false;
    unsigned itemIndex = 0;
    const auto status = VisitP2225Equipment(
        body, held ? Layout::HeldItem : Layout::Armor,
        [&](std::string_view fields) {
            if (!runtimeSeen) {
                std::size_t offset = 0;
                if (wire::readVarUInt<std::uint64_t>(fields, offset) != announcedRuntimeId ||
                    offset != fields.size())
                    writer.unsupported();
                runtimeSeen = true;
            } else if (static_cast<std::uint8_t>(fields[0]) >= kP120OrdinaryMainInventorySize ||
                       static_cast<std::uint8_t>(fields[1]) >= 9 || fields[2] != 0) {
                writer.unsupported(); // Only the authenticated player's main hotbar.
            }
            writer.append(fields);
            return Status::Converted;
        },
        [&](const P2225ItemInstanceNewView& stack) {
            if (!held && itemIndex++ == 4) {
                // Old armor ends after boots. A nonempty native body slot
                // cannot be dropped without losing real equipment.
                if (!IsP120NullStack(stack)) writer.unsupported();
            } else {
                WriteP120OrdinaryInventoryStack<Profile>(stack, *binding, writer);
            }
            return Status::Converted;
        });
    return status == Status::Converted ? writer.finish(output) : status;
}

} // namespace magicstar::packet_adapters::detail
