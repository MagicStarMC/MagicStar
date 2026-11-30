#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/Common/ItemIdentity.h"
#include "MagicStar/PacketAdapters/P2225/P2225BlockProjection.h"

#include <bit>
#include <functional>
#include <utility>

namespace magicstar::packet_adapters {

enum class ItemStackRequestConversionStatus { Converted, Malformed, Unsupported, TooLarge };

struct P1001ItemStackRequestDiagnostics {
    std::uint32_t requests = 0;
    std::uint32_t actions = 0;
    std::uint32_t firstAction = 256;
    std::uint32_t unsupportedAction = 256;
};

inline constexpr std::size_t kItemStackRequestFrameBudget = 64U * 1024U;
// Reserve the largest valid subclient header even for callers supplying only a body.
inline constexpr std::size_t kItemStackRequestBodyBudget = kItemStackRequestFrameBudget - 3;

using P1001StackRequestItemIdentity = ItemIdentity;
using P1001StackRequestItemResolver = std::function<std::optional<P1001StackRequestItemIdentity>(std::int16_t, std::uint32_t)>;
using StackRequestBlockProjector = std::optional<std::uint32_t>(*)(std::uint32_t);

enum class LegacyStackRequestLayout { Modern, P748, P729, P712, P685 };

namespace detail {
struct P1001StackRequestCursor {
    std::string_view bytes;
    std::size_t offset = 0;
    bool valid = true;
    bool tooLarge = false;
    std::string converted;
    StackRequestBlockProjector projectBlock;
    std::uint8_t maxContainer;
    LegacyStackRequestLayout layout;

    P1001StackRequestCursor(std::string_view body, StackRequestBlockProjector projector, std::uint8_t maximum,
                            LegacyStackRequestLayout stackLayout = LegacyStackRequestLayout::Modern)
        : bytes(body), projectBlock(projector), maxContainer(maximum), layout(stackLayout) {}

    std::string_view take(std::size_t count) {
        if (!valid || count > bytes.size() - offset) { valid = false; return {}; }
        auto span = bytes.substr(offset, count);
        offset += count;
        return span;
    }
    void copy(std::size_t count) { converted.append(take(count)); }
    std::uint8_t byte() {
        auto span = take(1);
        return span.empty() ? 0 : static_cast<std::uint8_t>(span[0]);
    }
    std::uint8_t boolean() {
        auto value = byte();
        if (value > 1) { valid = false; }
        return value;
    }
    std::uint32_t var32() {
        if (!valid) { return 0; }
        auto value = wire::readVarUInt<std::uint32_t>(bytes, offset);
        if (!value) { valid = false; return 0; }
        return *value;
    }
    std::uint32_t copyVar32() {
        auto start = offset;
        auto value = var32();
        converted.append(bytes.substr(start, offset - start));
        return value;
    }
    void fixed32(std::uint32_t value) {
        for (unsigned shift = 0; shift < 32; shift += 8) {
            converted.push_back(static_cast<char>(value >> shift));
        }
    }
    void signedVarToFixed32() {
        auto encoded = var32();
        fixed32((encoded >> 1) ^ (0U - (encoded & 1U)));
    }
    std::uint32_t count(std::uint32_t limit) {
        auto value = copyVar32();
        if (value > limit) { tooLarge = true; valid = false; }
        return valid ? value : 0;
    }
    void string() {
        auto size = copyVar32();
        if (size > 4096) { tooLarge = true; valid = false; return; }
        copy(size);
    }
    void slot() {
        auto container = byte();
        if (container > maxContainer) { valid = false; }
        converted.push_back(static_cast<char>(container));
        if (layout == LegacyStackRequestLayout::P685) {
            converted.push_back('\0');
        } else if (layout == LegacyStackRequestLayout::P712) {
            const auto dynamicId = take(4);
            // 712 reserves the full field even for a regular inventory; only dynamic slots use its ID.
            const bool dynamic = container == 63;
            if (!dynamic && valid && wire::little32(dynamicId) != 0) { valid = false; }
            converted.push_back(dynamic ? '\1' : '\0');
            if (dynamic) { converted.append(dynamicId); }
        } else {
            const auto dynamic = boolean();
            converted.push_back(static_cast<char>(dynamic));
            if (dynamic) { copy(4); }
        }
        copy(1);
        signedVarToFixed32();
    }
    bool recipeIngredient(const P1001StackRequestItemResolver& resolveItem) {
        auto type = byte();
        if (type > 4) { return false; }
        auto targetType = type == 4 ? 1 : type;
        std::string identifier;
        std::int32_t metadata = 0;
        switch (type) {
        case 0: break;
        case 1: {
            auto encodedId = take(2);
            if (!valid) { return false; }
            auto little16 = [](std::string_view span) {
                return static_cast<std::uint16_t>(static_cast<std::uint8_t>(span[0]))
                    | (static_cast<std::uint16_t>(static_cast<std::uint8_t>(span[1])) << 8);
            };
            auto id = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(little16(encodedId)));
            if (id == 0) { targetType = 0; break; }
            auto encodedMetadata = take(2);
            if (!valid || !resolveItem) { return false; }
            metadata = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(little16(encodedMetadata)));
            // A negative ingredient aux is a wildcard, not an item instance to construct.
            auto identity = resolveItem(id, metadata < 0 ? 0 : static_cast<std::uint32_t>(metadata));
            if (!identity) { return false; }
            identifier = std::move(identity->identifier);
            break;
        }
        case 2: case 3: {
            auto size = var32();
            if (size > 4096) { tooLarge = true; return false; }
            auto text = take(size);
            if (!valid) { return false; }
            identifier.assign(text);
            if (type == 2) { metadata = byte(); }
            break;
        }
        case 4: {
            auto size = var32();
            if (size > 256) { tooLarge = true; return false; }
            auto text = take(size);
            auto aux = take(2);
            if (!valid) { return false; }
            identifier.assign(text);
            auto bits = static_cast<std::uint16_t>(static_cast<std::uint8_t>(aux[0]))
                | (static_cast<std::uint16_t>(static_cast<std::uint8_t>(aux[1])) << 8);
            metadata = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(bits));
            break;
        }
        }
        if (targetType != 0 && (identifier.empty() || identifier.find('\0') != std::string::npos
            || (targetType == 1 && identifier.size() > 256))) { return false; }
        auto encodedCount = var32();
        auto count = std::bit_cast<std::int32_t>((encodedCount >> 1) ^ (0U - (encodedCount & 1U)));
        if (!valid || count < 0 || count > 65535) { return false; }
        wire::appendVarUInt32(converted, targetType);
        converted.push_back(static_cast<char>(targetType));
        if (targetType != 0) {
            wire::appendVarUInt32(converted, static_cast<std::uint32_t>(identifier.size()));
            converted.append(identifier);
            if (targetType == 1) {
                auto bits = std::bit_cast<std::uint32_t>(metadata);
                wire::appendVarUInt32(converted, (bits << 1) ^ (0U - (bits >> 31)));
            } else if (targetType == 2) {
                converted.push_back(static_cast<char>(metadata));
                converted.push_back('\0');
            }
        }
        converted.push_back(static_cast<char>(count));
        converted.push_back(static_cast<char>(count >> 8));
        return valid;
    }
    bool resultItem(const P1001StackRequestItemResolver& resolveItem) {
        auto encodedId = var32();
        auto id = std::bit_cast<std::int32_t>((encodedId >> 1) ^ (0U - (encodedId & 1U)));
        if (!valid) { return false; }
        if (id == 0) {
            // The old short air form is parseable, but native craft results require actual items.
            return false;
        }
        auto stackSize = take(2);
        auto aux = var32();
        auto encodedBlock = var32();
        auto block = (encodedBlock >> 1) ^ (0U - (encodedBlock & 1U));
        auto userDataStart = offset;
        auto userDataSize = var32();
        (void)take(userDataSize);
        if (!valid || id < -32768 || id > 32767 || aux > 32767 || !resolveItem) { return false; }
        auto identity = resolveItem(static_cast<std::int16_t>(id), aux);
        if (!identity || identity->identifier.empty() || identity->identifier.size() > 256
            || identity->identifier.find('\0') != std::string::npos) { return false; }
        if (block != 0) {
            // The actual item's block is authoritative. A lossy terrain alias is never inverted.
            auto projected = projectBlock(identity->blockNetworkId);
            if (!projected || *projected != block) { return false; }
        }
        converted.append("\1\1", 2); // Name descriptor variant and its legacy type selector.
        wire::appendVarUInt32(converted, static_cast<std::uint32_t>(identity->identifier.size()));
        converted.append(identity->identifier);
        wire::appendVarUInt32(converted, aux << 1); // Native descriptor aux is signed.
        converted.append(stackSize);
        wire::appendVarUInt32(converted, block == 0 ? 0 : identity->blockNetworkId);
        converted.append(bytes.substr(userDataStart, offset - userDataStart));
        return true;
    }
};

inline ItemStackRequestConversionStatus copyP1001StackRequest(
    P1001StackRequestCursor& cursor, P1001ItemStackRequestDiagnostics& counts, const P1001StackRequestItemResolver& resolveItem
) {
    using Status = ItemStackRequestConversionStatus;
    auto rejectAction = [&](std::uint8_t id) {
        if (counts.unsupportedAction == 256) { counts.unsupportedAction = id; }
    };
    (void)cursor.copyVar32(); // Request IDs retain their canonical zigzag representation.
    auto actions = cursor.count(512 - counts.actions);
    counts.actions += actions;
    for (std::uint32_t action = 0; action < actions && cursor.valid; ++action) {
        auto id = cursor.byte();
        if (!cursor.valid) { break; }
        if (counts.firstAction == 256) { counts.firstAction = id; }
        if (id > 19) { rejectAction(id); return Status::Unsupported; }
        auto targetId = static_cast<std::uint8_t>(id >= 18 ? id + 1 : id);
        // stackRequestActionVariant omits container actions 7/8; reserved action was inserted at 18.
        wire::appendVarUInt32(cursor.converted, targetId > 8 ? targetId - 2 : targetId);
        cursor.converted.push_back(static_cast<char>(targetId));
        switch (id) {
        case 7: case 8: rejectAction(id); [[fallthrough]];
        case 0: case 1: cursor.copy(1); cursor.slot(); cursor.slot(); break;
        case 2: cursor.slot(); cursor.slot(); break;
        case 3: {
            cursor.copy(1); cursor.slot();
            auto randomly = cursor.boolean();
            cursor.converted.push_back(static_cast<char>(randomly));
            break;
        }
        case 4: case 5: cursor.copy(1); cursor.slot(); break;
        case 6: cursor.copy(1); break;
        case 9: case 18: break;
        case 10: (void)cursor.copyVar32(); (void)cursor.copyVar32(); break;
        case 11:
            (void)cursor.copyVar32(); (void)cursor.copyVar32(); cursor.signedVarToFixed32(); break;
        case 12: case 14:
            (void)cursor.copyVar32();
            if (cursor.layout == LegacyStackRequestLayout::P685) { cursor.converted.push_back('\1'); }
            else { cursor.copy(1); }
            break;
        case 13: {
            (void)cursor.copyVar32();
            auto crafts = cursor.byte();
            auto duplicateCrafts = cursor.layout == LegacyStackRequestLayout::P685 ? crafts : cursor.byte();
            if (crafts == 0 || crafts != duplicateCrafts) { rejectAction(id); }
            cursor.converted.push_back(static_cast<char>(crafts));
            auto ingredients = cursor.count(512);
            for (std::uint32_t index = 0; index < ingredients && cursor.valid; ++index) {
                if (!cursor.recipeIngredient(resolveItem)) {
                    rejectAction(id);
                    return cursor.tooLarge ? Status::TooLarge : cursor.valid ? Status::Unsupported : Status::Malformed;
                }
            }
            break;
        }
        case 15:
            (void)cursor.copyVar32();
            if ((cursor.layout == LegacyStackRequestLayout::P712 || cursor.layout == LegacyStackRequestLayout::P729)
                && cursor.byte() != 1) { rejectAction(id); }
            cursor.copy(4);
            break;
        case 16: {
            auto recipe = cursor.var32();
            cursor.fixed32(recipe);
            if (cursor.layout == LegacyStackRequestLayout::P685) { cursor.converted.push_back('\1'); }
            else { cursor.copy(1); }
            (void)cursor.copyVar32();
            break;
        }
        case 17:
            cursor.string();
            if (cursor.layout == LegacyStackRequestLayout::Modern) { cursor.copy(1); }
            else { cursor.converted.push_back('\1'); }
            break;
        case 19: {
            auto items = cursor.count(512);
            if (items == 0) { rejectAction(id); }
            for (std::uint32_t index = 0; index < items && cursor.valid; ++index) {
                if (!cursor.resultItem(resolveItem)) { rejectAction(id); }
                if (cursor.converted.size() > kItemStackRequestBodyBudget) { return Status::TooLarge; }
            }
            cursor.copy(1);
            break;
        }
        }
        if (cursor.converted.size() > kItemStackRequestBodyBudget) { return Status::TooLarge; }
    }
    auto filters = cursor.count(128);
    for (std::uint32_t index = 0; index < filters && cursor.valid; ++index) { cursor.string(); }
    cursor.copy(4);
    if (cursor.tooLarge) { return Status::TooLarge; }
    return cursor.valid ? Status::Converted : Status::Malformed;
}
} // namespace detail

// PlayerAuthInput embeds one request, followed immediately by block actions.
[[nodiscard]] inline ItemStackRequestConversionStatus convertP1001SingleItemStackRequestPrefixToP2225(
    std::string_view bytes, std::size_t& consumed, std::string& output,
    const P1001StackRequestItemResolver& resolveItem = {},
    StackRequestBlockProjector projectBlock = projectP2225BlockNetworkIdToP1001,
    std::uint8_t maxContainer = 66,
    LegacyStackRequestLayout layout = LegacyStackRequestLayout::Modern
) {
    using Status = ItemStackRequestConversionStatus;
    detail::P1001StackRequestCursor cursor(bytes, projectBlock, maxContainer, layout);
    P1001ItemStackRequestDiagnostics counts;
    auto status = detail::copyP1001StackRequest(cursor, counts, resolveItem);
    if (status != Status::Converted) { return status; }
    if (cursor.offset > kItemStackRequestBodyBudget || cursor.converted.size() > kItemStackRequestBodyBudget) {
        return Status::TooLarge;
    }
    if (counts.unsupportedAction != 256) { return Status::Unsupported; }
    output = std::move(cursor.converted);
    consumed = cursor.offset;
    return Status::Converted;
}

// Fixed schemas: s6h-public-schemas.json, gophertunnel 6353c49 (1001) and 312cf3a (2225).
[[nodiscard]] inline ItemStackRequestConversionStatus convertP1001ItemStackRequestBodyToP2225(
    std::string_view body, std::string& output, P1001ItemStackRequestDiagnostics* diagnostics = nullptr,
    const P1001StackRequestItemResolver& resolveItem = {},
    StackRequestBlockProjector projectBlock = projectP2225BlockNetworkIdToP1001,
    std::uint8_t maxContainer = 66,
    LegacyStackRequestLayout layout = LegacyStackRequestLayout::Modern
) {
    using Status = ItemStackRequestConversionStatus;
    P1001ItemStackRequestDiagnostics counts;
    if (diagnostics) { *diagnostics = counts; }
    if (body.size() > kItemStackRequestBodyBudget) { return Status::TooLarge; }
    detail::P1001StackRequestCursor cursor{body, projectBlock, maxContainer, layout};
    auto finish = [&](Status status) {
        if (diagnostics) { *diagnostics = counts; }
        return status;
    };
    counts.requests = cursor.count(128);
    for (std::uint32_t request = 0; request < counts.requests && cursor.valid; ++request) {
        auto status = detail::copyP1001StackRequest(cursor, counts, resolveItem);
        if (status != Status::Converted) { return finish(status); }
    }
    if (cursor.tooLarge) { return finish(Status::TooLarge); }
    if (!cursor.valid || cursor.offset != body.size()) { return finish(Status::Malformed); }
    if (cursor.converted.size() > kItemStackRequestBodyBudget) { return finish(Status::TooLarge); }
    if (counts.unsupportedAction != 256) { return finish(Status::Unsupported); }
    output = std::move(cursor.converted);
    return finish(Status::Converted);
}

[[nodiscard]] inline ItemStackRequestConversionStatus convertP1001ItemStackRequestFrameToP2225(
    std::string_view frame, std::string& output, P1001ItemStackRequestDiagnostics* diagnostics = nullptr,
    const P1001StackRequestItemResolver& resolveItem = {},
    StackRequestBlockProjector projectBlock = projectP2225BlockNetworkIdToP1001,
    std::uint8_t maxContainer = 66
) {
    using Status = ItemStackRequestConversionStatus;
    if (diagnostics) { *diagnostics = {}; }
    if (frame.size() > kItemStackRequestFrameBudget) { return Status::TooLarge; }
    std::size_t offset = 0;
    auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 147) { return Status::Malformed; }
    std::string convertedBody;
    auto status = convertP1001ItemStackRequestBodyToP2225(frame.substr(offset), convertedBody, diagnostics, resolveItem, projectBlock, maxContainer);
    if (status != Status::Converted) { return status; }
    std::string converted(frame.substr(0, offset));
    converted.append(convertedBody);
    if (converted.size() > kItemStackRequestFrameBudget) { return Status::TooLarge; }
    output = std::move(converted);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
