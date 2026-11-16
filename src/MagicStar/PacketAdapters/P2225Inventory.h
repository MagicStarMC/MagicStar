#pragma once

#include "MagicStar/PacketAdapters/PacketWire.h"
#include "MagicStar/PacketAdapters/P2225BlockProjection.h"

#include <bit>
#include <cmath>

namespace magicstar::packet_adapters {

enum class P2225InventoryConversionStatus { Converted, Malformed, Unsupported, TooLarge };
inline constexpr std::size_t kP2225InventoryBodyBudget = 8U * 1024U * 1024U;

namespace detail {
class P2225InventoryCursor {
public:
    explicit P2225InventoryCursor(std::string_view bytes) : mBytes(bytes) {}
    std::uint32_t var32() {
        if (!mValid) { return 0; }
        auto value = wire::readVarUInt<std::uint32_t>(mBytes, mOffset);
        if (!value) { mValid = false; return 0; }
        return *value;
    }
    std::int32_t signed32() {
        auto value = var32();
        return std::bit_cast<std::int32_t>((value >> 1) ^ (0U - (value & 1U)));
    }
    std::string_view take(std::size_t count) {
        if (!mValid || count > remaining()) { mValid = false; return {}; }
        auto bytes = mBytes.substr(mOffset, count);
        mOffset += count;
        return bytes;
    }
    std::uint8_t byte() {
        auto bytes = take(1);
        return bytes.empty() ? 0 : static_cast<std::uint8_t>(bytes[0]);
    }
    bool boolean() {
        auto value = byte();
        if (value > 1) { mValid = false; }
        return value != 0;
    }
    std::string_view slice() { auto count = var32(); return take(count); }
    bool countFits(std::uint32_t count, std::size_t minimum) const { return mValid && count <= remaining() / minimum; }
    bool valid() const { return mValid; }
    bool finished() const { return mValid && mOffset == mBytes.size(); }
    std::size_t offset() const { return mOffset; }
    std::size_t remaining() const { return mBytes.size() - mOffset; }
    std::string_view since(std::size_t start) const { return mBytes.substr(start, mOffset - start); }
private:
    std::string_view mBytes;
    std::size_t mOffset = 0;
    bool mValid = true;
};

class P2225InventoryWriter {
public:
    void append(std::string_view bytes) {
        if (mTooLarge) { return; }
        if (bytes.size() > kP2225InventoryBodyBudget - mBytes.size()) { mTooLarge = true; return; }
        mBytes.append(bytes);
    }
    void zero() { append(std::string_view("\0", 1)); }
    void one() { append(std::string_view("\1", 1)); }
    void unsupported() { mUnsupported = true; }
    void var32(std::uint32_t value) {
        std::string encoded;
        wire::appendVarUInt32(encoded, value);
        append(encoded);
    }
    P2225InventoryConversionStatus finish(P2225InventoryCursor const& cursor, bool unsupported, std::string& output) {
        using Status = P2225InventoryConversionStatus;
        if (!cursor.finished()) { return Status::Malformed; }
        if (unsupported || mUnsupported) { return Status::Unsupported; }
        if (mTooLarge) { return Status::TooLarge; }
        output.swap(mBytes);
        return Status::Converted;
    }
private:
    std::string mBytes;
    bool mTooLarge = false;
    bool mUnsupported = false;
};

inline bool copyP2225InventoryItem(P2225InventoryCursor& cursor, P2225InventoryWriter& writer) {
    auto start = cursor.offset();
    (void)cursor.take(4); // Fixed item ID and count, including air.
    (void)cursor.var32();
    auto hasNetId = cursor.boolean();
    writer.append(cursor.since(start));
    start = cursor.offset();
    if (hasNetId) {
        // The old New item grammar retains a zero tag before the signed network ID.
        writer.zero();
        (void)cursor.signed32();
    }
    writer.append(cursor.since(start));
    auto blockId = cursor.var32();
    auto mapped = blockId == 0 ? std::optional<std::uint32_t>{0} : projectP2225BlockNetworkIdToP1001(blockId);
    if (!mapped) { writer.unsupported(); }
    writer.var32(mapped.value_or(0));
    start = cursor.offset();
    (void)cursor.slice();
    writer.append(cursor.since(start));
    return cursor.valid();
}

inline bool copyP2225FullContainerName(
    P2225InventoryCursor& cursor, P2225InventoryWriter& writer, bool& unsupported
) {
    auto start = cursor.offset();
    auto name = cursor.byte();
    if (cursor.boolean()) { (void)cursor.take(4); }
    if (!cursor.valid() || name > 70) { return false; }
    if (name > 66) { unsupported = true; }
    writer.append(cursor.since(start));
    return true;
}

inline bool copyP2225TransactionVector(P2225InventoryCursor& cursor, P2225InventoryWriter& writer, unsigned count) {
    auto start = cursor.offset();
    for (unsigned index = 0; index < count; ++index) {
        auto bytes = cursor.take(4);
        if (bytes.size() != 4 || !std::isfinite(std::bit_cast<float>(wire::little32(bytes)))) { return false; }
    }
    writer.append(cursor.since(start));
    return true;
}

inline bool copyP2225TransactionUse(P2225InventoryCursor& cursor, P2225InventoryWriter& writer, std::uint32_t variant) {
    auto start = cursor.offset();
    if (variant == 3) {
        bool nonzero = false;
        for (unsigned index = 0; index < 10; ++index) {
            auto byte = cursor.byte();
            if (!cursor.valid() || (index == 9 && byte > 1)) { return false; }
            nonzero |= (byte & 0x7fU) != 0;
            if ((byte & 0x80U) == 0) { break; }
        }
        if (!nonzero) { writer.unsupported(); }
    }
    auto action = cursor.signed32();
    if (action < 0 || action > (variant == 2 ? 3 : 1)) { writer.unsupported(); }
    if (variant == 2) {
        if (cursor.byte() > 2) { writer.unsupported(); }
        for (unsigned index = 0; index < 3; ++index) { (void)cursor.signed32(); }
        auto face = cursor.byte();
        if (face > 5 && face != 255) { writer.unsupported(); }
    }
    auto slot = cursor.signed32();
    if (slot < 0 || slot > 8) { writer.unsupported(); }
    writer.append(cursor.since(start));
    // The legacy reply has no hand field; all p1001 requests select main hand.
    if (variant != 4 && cursor.byte() != 0) { writer.unsupported(); }
    if (!copyP2225InventoryItem(cursor, writer)
        || !copyP2225TransactionVector(cursor, writer, variant == 4 ? 3 : 6)) { return false; }
    if (variant == 4) {
        if (cursor.byte() != 0) { writer.unsupported(); }
    } else if (variant == 2) {
        auto block = cursor.var32();
        auto projected = block == 0 ? std::optional<std::uint32_t>{0} : projectP2225TerrainBlockToP1001(block);
        if (!projected) { writer.unsupported(); }
        writer.var32(projected.value_or(0));
        start = cursor.offset();
        if (cursor.byte() > 1 || cursor.byte() > 1) { return false; }
        writer.append(cursor.since(start));
    }
    return cursor.valid();
}
} // namespace detail

[[nodiscard]] inline P2225InventoryConversionStatus convertP2225MobEquipmentToP1001(
    std::string_view body, std::string& output
) {
    using Status = P2225InventoryConversionStatus;
    if (body.size() > kP2225InventoryBodyBudget) { return Status::TooLarge; }
    std::size_t offset = 0;
    if (!wire::readVarUInt<std::uint64_t>(body, offset)) { return Status::Malformed; }
    detail::P2225InventoryCursor cursor(body.substr(offset));
    detail::P2225InventoryWriter writer;
    writer.append(body.substr(0, offset));
    if (!detail::copyP2225InventoryItem(cursor, writer)) { return Status::Malformed; }
    writer.append(cursor.take(3));
    return writer.finish(cursor, false, output);
}

[[nodiscard]] inline P2225InventoryConversionStatus convertP2225InventoryTransactionToP1001(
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
        for (std::uint32_t index = 0; index < count; ++index) {
            (void)cursor.byte();
            (void)cursor.slice();
        }
    }
    if (!cursor.valid()) { return Status::Malformed; }
    writer.append(cursor.since(0));
    auto start = cursor.offset();
    auto variant = cursor.var32();
    if (!cursor.valid() || variant > 4) { return Status::Malformed; }
    // The legacy native grammar retains presence tags around the variant and action list.
    writer.one();
    writer.append(cursor.since(start));
    start = cursor.offset();
    auto actions = cursor.var32();
    if (actions > 512) { return Status::TooLarge; }
    if (!cursor.countFits(actions, 20)) { return Status::Malformed; }
    writer.one();
    writer.append(cursor.since(start));
    for (std::uint32_t index = 0; index < actions; ++index) {
        start = cursor.offset();
        auto source = cursor.var32();
        writer.append(cursor.since(start));
        start = cursor.offset();
        auto hasWindow = cursor.boolean();
        if (hasWindow) { (void)cursor.byte(); }
        writer.one();
        writer.append(cursor.since(start));
        start = cursor.offset();
        auto hasFlags = cursor.boolean();
        if (hasFlags) { (void)cursor.var32(); }
        writer.one();
        writer.append(cursor.since(start));
        if ((source != 0 && source != 2 && source != 3 && source != 99999)
            || hasWindow != (source == 0 || source == 99999) || hasFlags != (source == 2)) {
            unsupported = true;
        }
        start = cursor.offset();
        (void)cursor.var32();
        writer.append(cursor.since(start));
        if (!detail::copyP2225InventoryItem(cursor, writer)
            || !detail::copyP2225InventoryItem(cursor, writer)) { return Status::Malformed; }
    }
    if (variant >= 2 && !detail::copyP2225TransactionUse(cursor, writer, variant)) { return Status::Malformed; }
    return writer.finish(cursor, unsupported, output);
}

[[nodiscard]] inline P2225InventoryConversionStatus convertP2225InventoryContentToP1001(
    std::string_view body, std::string& output
) {
    using Status = P2225InventoryConversionStatus;
    if (body.size() > kP2225InventoryBodyBudget) { return Status::TooLarge; }
    detail::P2225InventoryCursor cursor(body);
    detail::P2225InventoryWriter writer;
    (void)cursor.var32();
    auto count = cursor.var32();
    if (!cursor.countFits(count, 8)) { return Status::Malformed; }
    writer.append(cursor.since(0));
    for (std::uint32_t index = 0; index < count; ++index) {
        if (!detail::copyP2225InventoryItem(cursor, writer)) { return Status::Malformed; }
    }
    bool unsupported = false;
    if (!detail::copyP2225FullContainerName(cursor, writer, unsupported)
        || !detail::copyP2225InventoryItem(cursor, writer)) { return Status::Malformed; }
    return writer.finish(cursor, unsupported, output);
}

[[nodiscard]] inline P2225InventoryConversionStatus convertP2225InventorySlotToP1001(
    std::string_view body, std::string& output
) {
    using Status = P2225InventoryConversionStatus;
    if (body.size() > kP2225InventoryBodyBudget) { return Status::TooLarge; }
    detail::P2225InventoryCursor cursor(body);
    detail::P2225InventoryWriter writer;
    // Native Cereal writes this uint8 directly, including the None sentinel.
    // The legacy packet expects an unsigned varint for the same value.
    writer.var32(cursor.byte());
    auto prefixStart = cursor.offset();
    (void)cursor.var32();
    auto hasContainer = cursor.boolean();
    writer.append(cursor.since(prefixStart));
    bool unsupported = false;
    if (hasContainer && !detail::copyP2225FullContainerName(cursor, writer, unsupported)) { return Status::Malformed; }
    auto start = cursor.offset();
    auto hasStorage = cursor.boolean();
    writer.append(cursor.since(start));
    if (hasStorage && !detail::copyP2225InventoryItem(cursor, writer)) { return Status::Malformed; }
    if (!detail::copyP2225InventoryItem(cursor, writer)) { return Status::Malformed; }
    return writer.finish(cursor, unsupported, output);
}

[[nodiscard]] inline P2225InventoryConversionStatus convertP2225ItemStackResponseToP1001(
    std::string_view body, std::string& output
) {
    using Status = P2225InventoryConversionStatus;
    if (body.size() > kP2225InventoryBodyBudget) { return Status::TooLarge; }
    detail::P2225InventoryCursor cursor(body);
    detail::P2225InventoryWriter writer;
    auto responses = cursor.var32();
    if (!cursor.countFits(responses, 3)) { return Status::Malformed; }
    writer.append(cursor.since(0));
    bool unsupported = false;
    for (std::uint32_t response = 0; response < responses; ++response) {
        auto start = cursor.offset();
        auto status = cursor.byte();
        (void)cursor.signed32();
        writer.append(cursor.since(start));
        auto hasContainers = cursor.boolean();
        auto containers = hasContainers ? cursor.var32() : 0;
        if (status > 67 || !cursor.countFits(containers, 3)) { return Status::Malformed; }
        if (status == 0) { writer.var32(containers); }
        else if (containers != 0) { unsupported = true; }
        for (std::uint32_t container = 0; container < containers; ++container) {
            if (!detail::copyP2225FullContainerName(cursor, writer, unsupported)) { return Status::Malformed; }
            start = cursor.offset();
            auto slots = cursor.var32();
            if (!cursor.countFits(slots, 7)) { return Status::Malformed; }
            writer.append(cursor.since(start));
            for (std::uint32_t slot = 0; slot < slots; ++slot) {
                writer.append(cursor.take(3));
                auto hasStackId = cursor.boolean();
                start = cursor.offset();
                if (hasStackId) {
                    (void)cursor.signed32();
                    writer.append(cursor.since(start));
                } else { writer.zero(); }
                start = cursor.offset();
                auto customName = cursor.slice();
                writer.append(cursor.since(start));
                auto hasFilteredName = cursor.boolean();
                if (hasFilteredName) {
                    start = cursor.offset();
                    auto filteredName = cursor.slice();
                    // Legacy empty filtered names fall back to the custom name.
                    if (filteredName.empty() && !customName.empty()) { unsupported = true; }
                    writer.append(cursor.since(start));
                } else { writer.zero(); }
                start = cursor.offset();
                auto durability = cursor.signed32();
                if (!cursor.valid() || durability < -32768 || durability > 32767) { return Status::Malformed; }
                writer.append(cursor.since(start));
            }
        }
    }
    return writer.finish(cursor, unsupported, output);
}

} // namespace magicstar::packet_adapters
