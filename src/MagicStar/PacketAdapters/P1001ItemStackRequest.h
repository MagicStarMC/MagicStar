#pragma once

#include "MagicStar/PacketAdapters/PacketWire.h"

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

namespace detail {
struct P1001StackRequestCursor {
    std::string_view bytes;
    std::size_t offset = 0;
    bool valid = true;
    bool tooLarge = false;
    std::string converted;

    explicit P1001StackRequestCursor(std::string_view body) : bytes(body) {}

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
        auto start = offset;
        auto container = byte();
        if (container > 66) { valid = false; }
        if (boolean()) { (void)take(4); }
        (void)take(1);
        converted.append(bytes.substr(start, offset - start));
        signedVarToFixed32();
    }
    bool descriptor() {
        switch (byte()) {
        case 0: break;
        case 1: {
            auto id = take(2);
            if (id.size() == 2 && (id[0] != 0 || id[1] != 0)) { (void)take(2); }
            break;
        }
        case 2: string(); (void)byte(); break;
        case 3: case 5: string(); break;
        case 4: string(); (void)take(2); break;
        default: return false;
        }
        (void)var32();
        return true;
    }
    void legacyItem() {
        if (var32() == 0 || !valid) { return; }
        (void)take(2);
        (void)var32();
        (void)var32();
        auto size = var32();
        // User data is length-delimited and never forwarded from this unsupported action.
        (void)take(size);
    }
};
} // namespace detail

// Fixed schemas: s6h-public-schemas.json, gophertunnel 6353c49 (1001) and 312cf3a (2225).
[[nodiscard]] inline ItemStackRequestConversionStatus convertP1001ItemStackRequestBodyToP2225(
    std::string_view body, std::string& output, P1001ItemStackRequestDiagnostics* diagnostics = nullptr
) {
    using Status = ItemStackRequestConversionStatus;
    P1001ItemStackRequestDiagnostics counts;
    if (diagnostics) { *diagnostics = counts; }
    if (body.size() > kItemStackRequestBodyBudget) { return Status::TooLarge; }
    detail::P1001StackRequestCursor cursor{body};
    auto rejectAction = [&](std::uint8_t id) {
        if (counts.unsupportedAction == 256) { counts.unsupportedAction = id; }
    };
    auto finish = [&](Status status) {
        if (diagnostics) { *diagnostics = counts; }
        return status;
    };
    counts.requests = cursor.count(128);
    for (std::uint32_t request = 0; request < counts.requests && cursor.valid; ++request) {
        (void)cursor.copyVar32(); // Request IDs retain their canonical zigzag representation.
        auto actions = cursor.count(512 - counts.actions);
        counts.actions += actions;
        for (std::uint32_t action = 0; action < actions && cursor.valid; ++action) {
            auto id = cursor.byte();
            if (!cursor.valid) { break; }
            if (counts.firstAction == 256) { counts.firstAction = id; }
            if (id > 19) { rejectAction(id); return finish(Status::Unsupported); }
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
            case 12: case 14: (void)cursor.copyVar32(); cursor.copy(1); break;
            case 13: {
                rejectAction(id);
                (void)cursor.var32(); (void)cursor.take(2);
                auto ingredients = cursor.count(512);
                for (std::uint32_t index = 0; index < ingredients && cursor.valid; ++index) {
                    if (!cursor.descriptor()) { return finish(Status::Unsupported); }
                }
                break;
            }
            case 15: (void)cursor.copyVar32(); cursor.copy(4); break;
            case 16: {
                auto recipe = cursor.var32();
                cursor.fixed32(recipe);
                cursor.copy(1); (void)cursor.copyVar32();
                break;
            }
            case 17: cursor.string(); cursor.copy(1); break;
            case 19: {
                rejectAction(id);
                auto items = cursor.count(512);
                for (std::uint32_t index = 0; index < items && cursor.valid; ++index) { cursor.legacyItem(); }
                (void)cursor.byte();
                break;
            }
            }
            if (cursor.converted.size() > kItemStackRequestBodyBudget) { return finish(Status::TooLarge); }
        }
        auto filters = cursor.count(128);
        for (std::uint32_t index = 0; index < filters && cursor.valid; ++index) { cursor.string(); }
        cursor.copy(4);
    }
    if (cursor.tooLarge) { return finish(Status::TooLarge); }
    if (!cursor.valid || cursor.offset != body.size()) { return finish(Status::Malformed); }
    if (cursor.converted.size() > kItemStackRequestBodyBudget) { return finish(Status::TooLarge); }
    if (counts.unsupportedAction != 256) { return finish(Status::Unsupported); }
    output = std::move(cursor.converted);
    return finish(Status::Converted);
}

[[nodiscard]] inline ItemStackRequestConversionStatus convertP1001ItemStackRequestFrameToP2225(
    std::string_view frame, std::string& output, P1001ItemStackRequestDiagnostics* diagnostics = nullptr
) {
    using Status = ItemStackRequestConversionStatus;
    if (diagnostics) { *diagnostics = {}; }
    if (frame.size() > kItemStackRequestFrameBudget) { return Status::TooLarge; }
    std::size_t offset = 0;
    auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 147) { return Status::Malformed; }
    std::string convertedBody;
    auto status = convertP1001ItemStackRequestBodyToP2225(frame.substr(offset), convertedBody, diagnostics);
    if (status != Status::Converted) { return status; }
    std::string converted(frame.substr(0, offset));
    converted.append(convertedBody);
    if (converted.size() > kItemStackRequestFrameBudget) { return Status::TooLarge; }
    output = std::move(converted);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
