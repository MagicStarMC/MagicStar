#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"
#include "MagicStar/PacketAdapters/P1001/P1001ItemStackRequest.h"

#include <array>
#include <cmath>
#include <functional>

namespace magicstar::packet_adapters {

struct P1001TransactionResolvers {
    P1001StackRequestItemResolver item = nullptr;
    std::function<std::optional<std::uint32_t>(std::array<std::int32_t, 3> const&)> block;
};

struct P1001ActorInteraction {
    std::uint64_t runtimeId = 0;
    std::int32_t action = 0;
};

namespace detail {
inline bool copyP1001TransactionItem(
    P2225InventoryCursor& cursor, P2225InventoryWriter& writer, P1001TransactionResolvers const& resolve
) {
    const auto itemStart = cursor.offset();
    auto idBytes = cursor.take(2);
    (void)cursor.take(2);
    auto aux = cursor.var32();
    auto hasNetworkId = cursor.boolean();
    writer.append(cursor.since(itemStart));
    if (hasNetworkId) {
        if (cursor.var32() != 0) { writer.unsupported(); }
        const auto start = cursor.offset();
        (void)cursor.signed32();
        writer.append(cursor.since(start));
    }
    auto block = cursor.var32();
    std::uint32_t nativeBlock = 0;
    if (block != 0 && cursor.valid()) {
        auto encodedId = static_cast<std::uint16_t>(static_cast<std::uint8_t>(idBytes[0]))
            | (static_cast<std::uint16_t>(static_cast<std::uint8_t>(idBytes[1])) << 8);
        auto identity = resolve.item ? resolve.item(std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(encodedId)), aux)
                                     : std::nullopt;
        auto projected = identity ? projectP2225BlockNetworkIdToP1001(identity->blockNetworkId) : std::nullopt;
        if (!projected || *projected != block) { writer.unsupported(); }
        else { nativeBlock = identity->blockNetworkId; }
    }
    writer.var32(nativeBlock);
    const auto start = cursor.offset();
    (void)cursor.slice();
    writer.append(cursor.since(start));
    return cursor.since(itemStart) == kEmptyNetworkItem;
}

inline P2225InventoryConversionStatus copyP1001TransactionActions(
    P2225InventoryCursor& cursor, P2225InventoryWriter& writer, P1001TransactionResolvers const& resolve
) {
    using Status = P2225InventoryConversionStatus;
    auto count = cursor.var32();
    if (count > 512) { return Status::TooLarge; }
    if (!cursor.countFits(count, 22)) { return Status::Malformed; }
    writer.var32(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        auto start = cursor.offset();
        auto source = cursor.var32();
        writer.append(cursor.since(start));
        if (!cursor.boolean() || !cursor.valid()) { return Status::Malformed; }
        start = cursor.offset();
        auto hasWindow = cursor.boolean();
        if (hasWindow) { (void)cursor.byte(); }
        writer.append(cursor.since(start));
        if (!cursor.boolean() || !cursor.valid()) { return Status::Malformed; }
        start = cursor.offset();
        auto hasFlags = cursor.boolean();
        if (hasFlags) { (void)cursor.var32(); }
        (void)cursor.var32();
        writer.append(cursor.since(start));
        if ((source != 0 && source != 2 && source != 3 && source != 99999)
            || hasWindow != (source == 0 || source == 99999) || hasFlags != (source == 2)) {
            writer.unsupported();
        }
        copyP1001TransactionItem(cursor, writer, resolve);
        copyP1001TransactionItem(cursor, writer, resolve);
        if (!cursor.valid()) { return Status::Malformed; }
    }
    return Status::Converted;
}

struct P1001UseItemHeader {
    std::uint32_t action;
    std::uint32_t trigger;
    std::array<std::int32_t, 3> position{};
    std::int32_t face;
};

inline P1001UseItemHeader readP1001StandaloneUseItemHeader(P2225InventoryCursor& cursor) {
    P1001UseItemHeader header{};
    header.action = static_cast<std::uint32_t>(cursor.signed32());
    header.trigger = cursor.byte();
    for (auto& coordinate : header.position) { coordinate = cursor.signed32(); }
    auto face = cursor.byte();
    header.face = face == 255 ? -1 : face;
    return header;
}

inline P1001UseItemHeader readP1001EmbeddedUseItemHeader(P2225InventoryCursor& cursor) {
    P1001UseItemHeader header{};
    header.action = cursor.var32();
    header.trigger = cursor.var32();
    for (auto& coordinate : header.position) { coordinate = cursor.signed32(); }
    header.face = cursor.signed32();
    return header;
}

inline P2225InventoryConversionStatus copyP1001UseItemTail(
    P2225InventoryCursor& cursor, P2225InventoryWriter& writer, P1001UseItemHeader const& header,
    P1001TransactionResolvers const& resolve
) {
    using Status = P2225InventoryConversionStatus;
    auto const& [action, trigger, position, face] = header;
    writer.var32(action << 1);
    auto triggerByte = static_cast<char>(trigger);
    writer.append(std::string_view(&triggerByte, 1));
    for (auto coordinate : position) {
        auto bits = std::bit_cast<std::uint32_t>(coordinate);
        writer.var32((bits << 1) ^ (0U - (bits >> 31)));
    }
    const bool hasFace = face >= -1 && face <= 5;
    auto faceByte = static_cast<char>(action == 1 && !hasFace ? -1 : face);
    writer.append(std::string_view(&faceByte, 1));
    auto start = cursor.offset();
    auto slot = cursor.signed32();
    writer.append(cursor.since(start));
    // p1001 has no hand selector: its use-item interaction addresses the hotbar/main hand.
    writer.zero();
    const auto emptyHand = copyP1001TransactionItem(cursor, writer, resolve);
    start = cursor.offset();
    for (unsigned i = 0; i < 6; ++i) {
        auto value = cursor.take(4);
        if (value.size() != 4 || !std::isfinite(std::bit_cast<float>(wire::little32(value)))) {
            return Status::Malformed;
        }
    }
    writer.append(cursor.since(start));
    auto block = cursor.var32();
    if (!cursor.valid()) { return Status::Malformed; }
    if (action > 3 || trigger > 2 || (action != 1 && !hasFace) ||
        ((slot < 0 || slot > 8) && !(slot == -1 && emptyHand))) {
        writer.unsupported();
    }
    // A click-air transaction carries no world claim. Other actions must match the
    // actual owned dimension; display aliases are checked forward, never reversed.
    if (action == 1) { writer.zero(); }
    else {
        auto nativeBlock = resolve.block ? resolve.block(position) : std::nullopt;
        auto projected = nativeBlock ? projectP2225TerrainBlockToP1001(*nativeBlock) : std::nullopt;
        if (!projected || *projected != block) {
            // An unchanged hash names the same complete state in both registries.
            // Retain that client claim even after a world race; native validation
            // decides whether it is stale. This never selects an inverse alias.
            auto exact = projectP2225BlockNetworkIdToP1001(block);
            if (exact && *exact == block) { nativeBlock = block; }
            else { writer.unsupported(); nativeBlock.reset(); }
        }
        writer.var32(nativeBlock.value_or(0));
    }
    start = cursor.offset();
    auto prediction = cursor.byte();
    auto cooldown = cursor.byte();
    if (prediction > 1 || cooldown > 1) { return Status::Malformed; }
    writer.append(cursor.since(start));
    return cursor.valid() ? Status::Converted : Status::Malformed;
}

inline P2225InventoryConversionStatus copyP1001LegacySlots(
    P2225InventoryCursor& cursor, P2225InventoryWriter& writer
) {
    using Status = P2225InventoryConversionStatus;
    auto start = cursor.offset();
    auto count = cursor.var32();
    if (count > 512) { return Status::TooLarge; }
    if (!cursor.countFits(count, 2)) { return Status::Malformed; }
    for (std::uint32_t i = 0; i < count; ++i) { (void)cursor.byte(); (void)cursor.slice(); }
    writer.append(cursor.since(start));
    return cursor.valid() ? Status::Converted : Status::Malformed;
}

inline P2225InventoryConversionStatus copyP1001ActorInteraction(
    P2225InventoryCursor& cursor, P2225InventoryWriter& writer,
    P1001TransactionResolvers const& resolve, P1001ActorInteraction& interaction
) {
    using Status = P2225InventoryConversionStatus;
    auto start = cursor.offset();
    for (unsigned index = 0; index < 10; ++index) {
        auto byte = cursor.byte();
        if (!cursor.valid() || (index == 9 && byte > 1)) { return Status::Malformed; }
        interaction.runtimeId |= static_cast<std::uint64_t>(byte & 0x7fU) << (index * 7);
        if ((byte & 0x80U) == 0) { break; }
    }
    interaction.action = cursor.signed32();
    auto slot = cursor.signed32();
    writer.append(cursor.since(start));
    // Legacy actor interactions address the selected hotbar item in the main hand.
    writer.zero();
    const auto emptyHand = copyP1001TransactionItem(cursor, writer, resolve);
    start = cursor.offset();
    for (unsigned index = 0; index < 6; ++index) {
        auto value = cursor.take(4);
        if (value.size() != 4 || !std::isfinite(std::bit_cast<float>(wire::little32(value)))) {
            return Status::Malformed;
        }
    }
    writer.append(cursor.since(start));
    if (interaction.runtimeId == 0 || interaction.action < 0 || interaction.action > 1 ||
        ((slot < 0 || slot > 8) && !(slot == -1 && emptyHand))) {
        writer.unsupported();
    }
    return cursor.valid() ? Status::Converted : Status::Malformed;
}

inline P2225InventoryConversionStatus copyP1001ItemRelease(
    P2225InventoryCursor& cursor, P2225InventoryWriter& writer, P1001TransactionResolvers const& resolve
) {
    using Status = P2225InventoryConversionStatus;
    auto start = cursor.offset();
    auto action = cursor.signed32();
    auto slot = cursor.signed32();
    writer.append(cursor.since(start));
    const auto emptyHand = copyP1001TransactionItem(cursor, writer, resolve);
    start = cursor.offset();
    for (unsigned index = 0; index < 3; ++index) {
        auto value = cursor.take(4);
        if (value.size() != 4 || !std::isfinite(std::bit_cast<float>(wire::little32(value)))) {
            return Status::Malformed;
        }
    }
    writer.append(cursor.since(start));
    // Unlike use/attack, the new release hand selector follows the head position.
    writer.zero();
    if (action < 0 || action > 1 || ((slot < 0 || slot > 8) && !(slot == -1 && emptyHand))) {
        writer.unsupported();
    }
    return cursor.valid() ? Status::Converted : Status::Malformed;
}
} // namespace detail

[[nodiscard]] inline P2225InventoryConversionStatus convertP1001MobEquipmentFrameToP2225(
    std::string_view frame, std::string& output, P1001TransactionResolvers const& resolve = {}
) {
    using Status = P2225InventoryConversionStatus;
    if (frame.size() > kP2225InventoryBodyBudget) { return Status::TooLarge; }
    std::size_t offset = 0;
    auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 31
        || !wire::readVarUInt<std::uint64_t>(frame, offset)) { return Status::Malformed; }
    detail::P2225InventoryCursor cursor(frame.substr(offset));
    detail::P2225InventoryWriter writer;
    writer.append(frame.substr(0, offset));
    detail::copyP1001TransactionItem(cursor, writer, resolve);
    writer.append(cursor.take(3));
    return writer.finish(cursor, false, output);
}

// Embedded PlayerInventoryAction has no legacy-presence byte in p1001.
[[nodiscard]] inline P2225InventoryConversionStatus convertP1001ItemInteractionPrefixToP2225(
    std::string_view bytes, std::size_t& consumed, std::string& output,
    P1001TransactionResolvers const& resolve = {}
) {
    using Status = P2225InventoryConversionStatus;
    detail::P2225InventoryCursor cursor(bytes);
    detail::P2225InventoryWriter writer;
    auto request = cursor.signed32();
    writer.append(cursor.since(0));
    auto legacy = request < -1 && request % 2 == 0;
    if (legacy) {
        writer.one();
        auto status = detail::copyP1001LegacySlots(cursor, writer);
        if (status != Status::Converted) { return status; }
    } else { writer.zero(); }
    auto status = detail::copyP1001TransactionActions(cursor, writer, resolve);
    if (status != Status::Converted) { return status; }
    auto header = detail::readP1001EmbeddedUseItemHeader(cursor);
    status = detail::copyP1001UseItemTail(cursor, writer, header, resolve);
    if (status != Status::Converted) { return status; }
    auto size = cursor.offset();
    detail::P2225InventoryCursor complete(bytes.substr(0, size));
    (void)complete.take(size);
    status = writer.finish(complete, false, output);
    if (status == Status::Converted) { consumed = size; }
    return status;
}

[[nodiscard]] inline P2225InventoryConversionStatus convertP1001InventoryTransactionBodyToP2225(
    std::string_view body, std::string& output, P1001TransactionResolvers const& resolve = {},
    P1001ActorInteraction* observedActor = nullptr
) {
    using Status = P2225InventoryConversionStatus;
    if (body.size() > kP2225InventoryBodyBudget) { return Status::TooLarge; }
    detail::P2225InventoryCursor cursor(body);
    detail::P2225InventoryWriter writer;
    auto request = cursor.signed32();
    auto hasLegacy = cursor.boolean();
    bool unsupported = hasLegacy != (request < -1 && request % 2 == 0);
    if (hasLegacy) {
        detail::P2225InventoryWriter ignored;
        auto status = detail::copyP1001LegacySlots(cursor, ignored);
        if (status != Status::Converted) { return status; }
    }
    if (!cursor.valid()) { return Status::Malformed; }
    writer.append(cursor.since(0));
    if (!cursor.boolean() || !cursor.valid()) { return Status::Malformed; }
    auto start = cursor.offset();
    auto variant = cursor.var32();
    if (!cursor.valid() || variant > 4) { return Status::Malformed; }
    writer.append(cursor.since(start));
    if (!cursor.boolean() || !cursor.valid()) { return Status::Malformed; }
    auto status = detail::copyP1001TransactionActions(cursor, writer, resolve);
    if (status != Status::Converted) { return status; }
    P1001ActorInteraction interaction;
    if (variant == 2) {
        auto header = detail::readP1001StandaloneUseItemHeader(cursor);
        status = detail::copyP1001UseItemTail(cursor, writer, header, resolve);
        if (status != Status::Converted) { return status; }
    } else if (variant == 3) {
        status = detail::copyP1001ActorInteraction(cursor, writer, resolve, interaction);
        if (status != Status::Converted) { return status; }
    } else if (variant == 4) {
        status = detail::copyP1001ItemRelease(cursor, writer, resolve);
        if (status != Status::Converted) { return status; }
    }
    status = writer.finish(cursor, unsupported, output);
    if (status == Status::Converted && observedActor) { *observedActor = interaction; }
    return status;
}

[[nodiscard]] inline P2225InventoryConversionStatus convertP1001InventoryTransactionFrameToP2225(
    std::string_view frame, std::string& output, P1001TransactionResolvers const& resolve = {},
    P1001ActorInteraction* observedActor = nullptr
) {
    using Status = P2225InventoryConversionStatus;
    if (frame.size() > kP2225InventoryBodyBudget) { return Status::TooLarge; }
    std::size_t offset = 0;
    auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 30) { return Status::Malformed; }
    std::string body;
    P1001ActorInteraction interaction;
    auto status = convertP1001InventoryTransactionBodyToP2225(frame.substr(offset), body, resolve, &interaction);
    if (status != Status::Converted) { return status; }
    std::string converted(frame.substr(0, offset));
    converted.append(body);
    if (converted.size() > kP2225InventoryBodyBudget) { return Status::TooLarge; }
    output.swap(converted);
    if (observedActor) { *observedActor = interaction; }
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
