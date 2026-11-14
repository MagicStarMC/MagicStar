#pragma once

#include "MagicStar/PacketAdapters/P2225Inventory.h"

namespace magicstar::packet_adapters {

namespace detail {
inline bool copyP2225CreativeItem(P2225InventoryCursor& cursor, P2225InventoryWriter& writer) {
    auto start = cursor.offset();
    auto itemId = cursor.signed32();
    writer.append(cursor.since(start));
    start = cursor.offset();
    (void)cursor.take(2);
    (void)cursor.var32();
    auto countAndMetadata = cursor.since(start);
    auto blockId = cursor.signed32();
    start = cursor.offset();
    (void)cursor.slice();
    if (!cursor.valid()) { return false; }
    // Native Cereal retains every field for air; the legacy Item stops after its zero ID.
    if (itemId == 0) { return true; }
    writer.append(countAndMetadata);
    auto mapped = blockId == 0 ? std::optional<std::uint32_t>{0}
                              : projectP2225BlockNetworkIdToP1001(std::bit_cast<std::uint32_t>(blockId));
    if (!mapped) { writer.unsupported(); }
    // Projection IDs are uint32 bit patterns, while Creative Item uses signed zigzag on the wire.
    auto bits = mapped.value_or(0);
    writer.var32((bits << 1) ^ (0U - (bits >> 31)));
    writer.append(cursor.since(start));
    return true;
}
} // namespace detail

[[nodiscard]] inline P2225InventoryConversionStatus convertP2225CreativeContentToP1001(
    std::string_view body, std::string& output
) {
    using Status = P2225InventoryConversionStatus;
    if (body.size() > kP2225InventoryBodyBudget) { return Status::TooLarge; }
    detail::P2225InventoryCursor cursor(body);
    detail::P2225InventoryWriter writer;
    auto groups = cursor.var32();
    if (!cursor.countFits(groups, 8)) { return Status::Malformed; }
    writer.append(cursor.since(0));
    for (std::uint32_t index = 0; index < groups; ++index) {
        auto category = cursor.byte();
        writer.append(std::string_view(reinterpret_cast<char const*>(&category), 1));
        writer.append(std::string_view("\0\0\0", 3));
        auto start = cursor.offset();
        (void)cursor.slice();
        writer.append(cursor.since(start));
        if (!detail::copyP2225CreativeItem(cursor, writer)) { return Status::Malformed; }
    }
    auto start = cursor.offset();
    auto entries = cursor.var32();
    if (!cursor.countFits(entries, 8)) { return Status::Malformed; }
    writer.append(cursor.since(start));
    for (std::uint32_t index = 0; index < entries; ++index) {
        start = cursor.offset();
        (void)cursor.var32();
        writer.append(cursor.since(start));
        if (!detail::copyP2225CreativeItem(cursor, writer)) { return Status::Malformed; }
        start = cursor.offset();
        (void)cursor.var32();
        writer.append(cursor.since(start));
    }
    return writer.finish(cursor, false, output);
}

} // namespace magicstar::packet_adapters
