#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

#include <bit>

namespace magicstar::packet_adapters {

inline constexpr std::size_t kInventorySlotBodyBudget = 8U * 1024U * 1024U;

struct ModernSlotItemView {
    std::int16_t id = 0;
    std::uint16_t count = 0;
    std::uint32_t metadata = 0;
    std::optional<std::int32_t> stackId;
    std::uint32_t blockId = 0;
    std::string_view extra;
};

struct SlotContainerView {
    std::uint8_t name = 0;
    std::optional<std::uint32_t> dynamicId;
};

struct P1001InventorySlotView {
    std::uint32_t window = 0;
    std::uint32_t slot = 0;
    std::optional<SlotContainerView> container;
    std::optional<ModernSlotItemView> storage;
    ModernSlotItemView item;

    // All strings borrow the unchanged native body and are used only while that body remains alive.
    [[nodiscard]] static std::optional<P1001InventorySlotView> read(std::string_view body) {
        if (body.size() > kInventorySlotBodyBudget) { return std::nullopt; }
        std::size_t offset = 0;
        auto read32 = [&]() { return wire::readVarUInt<std::uint32_t>(body, offset); };
        auto presence = [&]() -> std::optional<bool> {
            if (offset == body.size() || static_cast<std::uint8_t>(body[offset]) > 1) { return std::nullopt; }
            return body[offset++] != 0;
        };
        auto item = [&]() -> std::optional<ModernSlotItemView> {
            if (body.size() - offset < 4) { return std::nullopt; }
            auto prefix = wire::little32(body.substr(offset, 4));
            offset += 4;
            ModernSlotItemView parsed;
            parsed.id = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(prefix));
            parsed.count = static_cast<std::uint16_t>(prefix >> 16);
            auto metadata = read32();
            auto hasStackId = presence();
            if (!metadata || !hasStackId) { return std::nullopt; }
            parsed.metadata = *metadata;
            if (*hasStackId) {
                auto tag = read32();
                auto stack = read32();
                if (!tag || *tag != 0 || !stack) { return std::nullopt; }
                parsed.stackId = std::bit_cast<std::int32_t>((*stack >> 1) ^ (0U - (*stack & 1U)));
            }
            auto block = read32();
            auto length = read32();
            if (!block || !length || *length > body.size() - offset) { return std::nullopt; }
            parsed.blockId = *block;
            parsed.extra = body.substr(offset, *length);
            offset += *length;
            return parsed;
        };
        P1001InventorySlotView parsed;
        auto window = read32();
        auto slot = read32();
        auto hasContainer = presence();
        if (!window || !slot || !hasContainer) { return std::nullopt; }
        parsed.window = *window;
        parsed.slot = *slot;
        if (*hasContainer) {
            if (offset == body.size()) { return std::nullopt; }
            SlotContainerView container;
            container.name = static_cast<std::uint8_t>(body[offset++]);
            auto dynamic = presence();
            if (!dynamic) { return std::nullopt; }
            if (*dynamic) {
                if (body.size() - offset < 4) { return std::nullopt; }
                container.dynamicId = wire::little32(body.substr(offset, 4));
                offset += 4;
            }
            parsed.container = container;
        }
        auto hasStorage = presence();
        if (!hasStorage) { return std::nullopt; }
        if (*hasStorage) {
            parsed.storage = item();
            if (!parsed.storage) { return std::nullopt; }
        }
        auto mainItem = item();
        if (!mainItem || offset != body.size()) { return std::nullopt; }
        parsed.item = *mainItem;
        return parsed;
    }
};

} // namespace magicstar::packet_adapters
