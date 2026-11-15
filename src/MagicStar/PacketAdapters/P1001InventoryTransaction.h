#pragma once

#include "MagicStar/PacketAdapters/P2225Inventory.h"

namespace magicstar::packet_adapters {

// First inbound slice: normal and mismatch transactions without block-state IDs.
// Projected terrain IDs are not a reversible item registry.
[[nodiscard]] inline P2225InventoryConversionStatus convertP1001InventoryTransactionBodyToP2225(
    std::string_view body, std::string& output
) {
    using Status = P2225InventoryConversionStatus;
    if (body.size() > kP2225InventoryBodyBudget) { return Status::TooLarge; }
    detail::P2225InventoryCursor cursor(body);
    detail::P2225InventoryWriter writer;
    auto request = cursor.signed32();
    auto hasLegacy = cursor.boolean();
    bool unsupported = hasLegacy != (request < -1 && request % 2 == 0);
    if (hasLegacy) {
        auto count = cursor.var32();
        if (!cursor.countFits(count, 2)) { return Status::Malformed; }
        for (std::uint32_t i = 0; i < count; ++i) {
            (void)cursor.byte();
            (void)cursor.slice();
        }
    }
    if (!cursor.valid()) { return Status::Malformed; }
    writer.append(cursor.since(0));
    if (!cursor.boolean() || !cursor.valid()) { return Status::Malformed; }
    auto start = cursor.offset();
    auto variant = cursor.var32();
    if (!cursor.valid() || variant > 4) { return Status::Malformed; }
    if (variant > 1) { return Status::Unsupported; }
    writer.append(cursor.since(start));
    if (!cursor.boolean() || !cursor.valid()) { return Status::Malformed; }
    start = cursor.offset();
    auto count = cursor.var32();
    if (count > 512) { return Status::TooLarge; }
    if (!cursor.countFits(count, 22)) { return Status::Malformed; }
    writer.append(cursor.since(start));

    auto copyItem = [&] {
        auto prefix = cursor.offset();
        (void)cursor.take(4);
        (void)cursor.var32();
        auto hasNetworkId = cursor.boolean();
        writer.append(cursor.since(prefix));
        if (hasNetworkId) {
            if (cursor.var32() != 0) { unsupported = true; }
            prefix = cursor.offset();
            (void)cursor.signed32();
            writer.append(cursor.since(prefix));
        }
        prefix = cursor.offset();
        if (cursor.var32() != 0) { unsupported = true; }
        (void)cursor.slice();
        writer.append(cursor.since(prefix));
    };
    for (std::uint32_t i = 0; i < count; ++i) {
        start = cursor.offset();
        auto source = cursor.var32();
        writer.append(cursor.since(start));
        if (!cursor.boolean() || !cursor.valid()) { return Status::Malformed; }
        start = cursor.offset();
        auto hasWindow = cursor.boolean();
        if (hasWindow) { (void)cursor.take(1); }
        writer.append(cursor.since(start));
        if (!cursor.boolean() || !cursor.valid()) { return Status::Malformed; }
        start = cursor.offset();
        auto hasFlags = cursor.boolean();
        if (hasFlags) { (void)cursor.var32(); }
        (void)cursor.var32();
        writer.append(cursor.since(start));
        if ((source != 0 && source != 2 && source != 3 && source != 99999)
            || hasWindow != (source == 0 || source == 99999) || hasFlags != (source == 2)) {
            unsupported = true;
        }
        copyItem();
        copyItem();
        if (!cursor.valid()) { return Status::Malformed; }
    }
    return writer.finish(cursor, unsupported, output);
}

[[nodiscard]] inline P2225InventoryConversionStatus convertP1001InventoryTransactionFrameToP2225(
    std::string_view frame, std::string& output
) {
    using Status = P2225InventoryConversionStatus;
    if (frame.size() > kP2225InventoryBodyBudget) { return Status::TooLarge; }
    std::size_t offset = 0;
    auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 30) { return Status::Malformed; }
    std::string body;
    auto status = convertP1001InventoryTransactionBodyToP2225(frame.substr(offset), body);
    if (status != Status::Converted) { return status; }
    std::string converted(frame.substr(0, offset));
    converted.append(body);
    if (converted.size() > kP2225InventoryBodyBudget) { return Status::TooLarge; }
    output.swap(converted);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
