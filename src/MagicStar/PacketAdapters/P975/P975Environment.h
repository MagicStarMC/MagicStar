#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters {
enum class P975EnvironmentStatus { Converted, Invalid, Unsupported, CapacityExceeded };
inline constexpr std::size_t kP975EnvironmentBodyBudget = 1024U * 1024U;
inline constexpr std::uint32_t kP975BossPacketId = 74;
inline constexpr std::uint32_t kP975GraphicsPacketId = 331;
inline constexpr std::uint32_t kP975AttributeLayerPacketId = 345;

namespace p975_environment {
struct Cursor {
    std::string_view bytes;
    std::size_t offset = 0;
    bool valid = true;
    std::uint32_t integer() {
        auto value = wire::readVarUInt<std::uint32_t>(bytes, offset);
        if (!value) { valid = false; return 0; }
        return *value;
    }
    std::string_view fixed(std::size_t count) {
        if (!valid || count > bytes.size() - offset) { valid = false; return {}; }
        auto value = bytes.substr(offset, count); offset += count; return value;
    }
    std::uint8_t byte() { auto span = fixed(1); return span.empty() ? 0 : static_cast<std::uint8_t>(span[0]); }
    bool boolean() { auto value = byte(); if (value > 1) valid = false; return value != 0; }
    std::string_view text() { auto count = integer(); return fixed(count); }
    void scalar() { auto value = fixed(4); if (valid && (wire::little32(value) & 0x7f800000U) == 0x7f800000U) valid = false; }
    void optionalScalar() { if (boolean()) scalar(); }
    std::string_view unique() {
        auto start = offset;
        if (!wire::readVarUInt<std::uint64_t>(bytes, offset)) valid = false;
        return bytes.substr(start, offset - start);
    }
    bool complete() const { return valid && offset == bytes.size(); }
};
struct Boss {
    std::string_view boss, player, title, filtered, health;
    std::uint32_t type = 0, colour = 0, overlay = 0;
    bool flags = false;
};
inline bool readBoss2225(Cursor& c, Boss& b) {
    b.boss = c.unique(); b.type = c.byte();
    auto start = c.offset; c.text(); b.title = c.bytes.substr(start, c.offset - start);
    start = c.offset; c.text(); b.filtered = c.bytes.substr(start, c.offset - start);
    start = c.offset; c.scalar(); b.health = c.bytes.substr(start, c.offset - start);
    b.colour = c.byte(); b.overlay = c.byte();
    return c.complete() && b.type <= 8 && b.colour <= 7 && b.overlay <= 4;
}
inline bool readBoss975(Cursor& c, Boss& b) {
    b.boss = c.unique(); b.type = c.integer();
    if (b.type > 8) return false;
    b.title = b.filtered = std::string_view("\0", 1);
    b.health = std::string_view("\0\0\0\0", 4);
    if (b.type == 0 || b.type == 5) {
        auto start = c.offset; c.text(); b.title = c.bytes.substr(start, c.offset - start);
        start = c.offset; c.text(); b.filtered = c.bytes.substr(start, c.offset - start);
    }
    if (b.type == 0 || b.type == 4) { auto start = c.offset; c.scalar(); b.health = c.bytes.substr(start, c.offset - start); }
    if (b.type == 1 || b.type == 3 || b.type == 8) b.player = c.unique();
    if (b.type == 0 || b.type == 6) { auto flags = c.fixed(2); b.flags = c.valid && (flags[0] != 0 || flags[1] != 0); }
    if (b.type == 0 || b.type == 6 || b.type == 7) { b.colour = c.integer(); b.overlay = c.integer(); }
    return c.complete() && b.colour <= 6 && b.overlay <= 4;
}
inline bool hasColour(const Boss& b) { return b.type == 0 || b.type == 6 || b.type == 7; }
inline bool hasPlayer(const Boss& b) { return b.type == 1 || b.type == 3 || b.type == 8; }
inline bool graphicsPrefix(Cursor& c) {
    auto count = c.integer();
    if (count > (c.bytes.size() - c.offset) / 16) return false;
    for (std::uint32_t i = 0; i < count && c.valid; ++i) for (int j = 0; j < 4; ++j) c.scalar();
    c.optionalScalar();
    if (c.boolean()) for (int j = 0; j < 3; ++j) c.scalar();
    c.text(); return c.valid;
}
inline void appendText(std::string& output, std::string_view value) {
    wire::appendVarUInt32(output, static_cast<std::uint32_t>(value.size()));
    output.append(value);
}
inline std::string attribute(Cursor& c, bool& unsupported) {
    static constexpr std::string_view operations[] = {
        "override", "alpha_blend", "add", "subtract", "multiply", "minimum", "maximum",
        "and", "nand", "or", "nor", "xor", "xnor"
    };
    auto type = c.integer();
    if (type > 2) { c.valid = false; return {}; }
    std::string converted; wire::appendVarUInt32(converted, type);
    auto valueStart = c.offset;
    if (type == 0) c.boolean(); else if (type == 1) c.scalar(); else c.fixed(4);
    converted.append(c.bytes.substr(valueStart, c.offset - valueStart));
    std::uint32_t operation = 0;
    if (c.boolean()) {
        auto bytes = c.fixed(4);
        if (c.valid) operation = wire::little32(bytes);
        if (operation > (type == 0 ? 7U : type == 1 ? 6U : 4U)) c.valid = false;
    } else {
        // The 2225 optional operator's engine default is not established by
        // the public 975 serializer. Do not invent an explicit 975 operator.
        unsupported = true;
    }
    if (c.valid) appendText(converted, operations[type == 0 && operation > 1 ? operation + 5 : operation]);
    if (type == 1) {
        auto constraints = c.offset; c.optionalScalar(); c.optionalScalar();
        converted.append(c.bytes.substr(constraints, c.offset - constraints));
    }
    // 975 uses Color255RGBA (a tagged string/int[4]); the source packed
    // int32's channel order has no verified correspondence yet.
    if (type == 2) unsupported = true;
    return converted;
}
inline void settings(Cursor& c) { c.fixed(4); c.scalar(); c.boolean(); c.boolean(); }
inline void environments(Cursor& c, std::string& converted, bool& unsupported) {
    auto count = c.integer();
    if (count > 1024) { c.valid = false; return; }
    wire::appendVarUInt32(converted, count);
    for (std::uint32_t i = 0; i < count && c.valid; ++i) {
        auto name = c.text(); auto type = c.integer();
        if (type > 2) { c.valid = false; return; }
        auto value = attribute(c, unsupported);
        if (type == 0) {
            // Cloudburst 7163a6a v975 inherits v944's optional from/value/to,
            // fixed ticks and string easing. Native 26.20.7's opaque storage
            // accommodates this layout; no native wire execution is claimed.
            appendText(converted, name); converted.push_back('\0'); converted.append(value);
            converted.append(9, '\0'); appendText(converted, "linear");
        }
        if (type != 0) {
            unsupported = true;
            attribute(c, unsupported); c.integer(); c.integer();
            auto easing = c.integer(); if ((easing & 1U) != 0 || (easing >> 1) > 31) c.valid = false;
            c.text();
            if (type == 2) { c.integer(); c.text(); if (c.byte() != 0) c.valid = false; c.integer(); }
        }
    }
}
} // namespace p975_environment

[[nodiscard]] inline P975EnvironmentStatus ConvertP2225BossBodyToP975(std::string_view body, std::string& output) {
    if (body.size() > kP975EnvironmentBodyBudget) return P975EnvironmentStatus::CapacityExceeded;
    p975_environment::Cursor c{body}; p975_environment::Boss b;
    if (!p975_environment::readBoss2225(c, b)) return P975EnvironmentStatus::Invalid;
    // 2193 removed player identity; pink and Rebecca purple have no 975 colour.
    if (p975_environment::hasPlayer(b) || (p975_environment::hasColour(b) && (b.colour == 0 || b.colour == 6))) return P975EnvironmentStatus::Unsupported;
    std::string converted(b.boss); wire::appendVarUInt32(converted, b.type);
    if (b.type == 0 || b.type == 5) { converted.append(b.title); converted.append(b.filtered); }
    if (b.type == 0 || b.type == 4) converted.append(b.health);
    if (b.type == 0 || b.type == 6) converted.append(2, '\0');
    if (p975_environment::hasColour(b)) { wire::appendVarUInt32(converted, b.colour == 7 ? 6 : b.colour); wire::appendVarUInt32(converted, b.overlay); }
    if (converted.size() > kP975EnvironmentBodyBudget) return P975EnvironmentStatus::CapacityExceeded;
    output.swap(converted); return P975EnvironmentStatus::Converted;
}
[[nodiscard]] inline P975EnvironmentStatus ConvertP975BossBodyToP2225(std::string_view body, std::string& output) {
    if (body.size() > kP975EnvironmentBodyBudget) return P975EnvironmentStatus::CapacityExceeded;
    p975_environment::Cursor c{body}; p975_environment::Boss b;
    if (!p975_environment::readBoss975(c, b)) return P975EnvironmentStatus::Invalid;
    if (b.flags || p975_environment::hasPlayer(b) || (p975_environment::hasColour(b) && b.colour == 0)) return P975EnvironmentStatus::Unsupported;
    std::string converted(b.boss); converted.push_back(static_cast<char>(b.type));
    converted.append(b.title); converted.append(b.filtered); converted.append(b.health);
    converted.push_back(static_cast<char>(b.colour == 6 ? 7 : b.colour)); converted.push_back(static_cast<char>(b.overlay));
    if (converted.size() > kP975EnvironmentBodyBudget) return P975EnvironmentStatus::CapacityExceeded;
    output.swap(converted); return P975EnvironmentStatus::Converted;
}
[[nodiscard]] inline P975EnvironmentStatus ConvertP2225GraphicsBodyToP975(std::string_view body, std::string& output) {
    if (body.size() > kP975EnvironmentBodyBudget) return P975EnvironmentStatus::CapacityExceeded;
    p975_environment::Cursor c{body};
    if (!p975_environment::graphicsPrefix(c)) return P975EnvironmentStatus::Invalid;
    auto prefix = c.offset; bool player = c.boolean(); if (player) c.text();
    auto suffix = c.offset; auto parameter = c.byte(); c.boolean();
    if (!c.complete()) return P975EnvironmentStatus::Invalid;
    if (player || parameter > 51) return P975EnvironmentStatus::Unsupported;
    std::string converted(body.substr(0, prefix)); converted.append(body.substr(suffix));
    output.swap(converted); return P975EnvironmentStatus::Converted;
}
[[nodiscard]] inline P975EnvironmentStatus ConvertP2225AttributeLayerBodyToP975(std::string_view body, std::string& output) {
    if (body.size() > kP975EnvironmentBodyBudget) return P975EnvironmentStatus::CapacityExceeded;
    p975_environment::Cursor c{body}; bool unsupported = false; auto type = c.integer();
    std::string converted; std::size_t copied = 0;
    auto environments = [&] {
        converted.append(body.substr(copied, c.offset - copied));
        p975_environment::environments(c, converted, unsupported); copied = c.offset;
    };
    if (type == 0) {
        auto count = c.integer(); if (count > 512) return P975EnvironmentStatus::Invalid;
        for (std::uint32_t i = 0; i < count && c.valid; ++i) { c.text(); c.integer(); p975_environment::settings(c); environments(); }
    } else if (type <= 3) {
        c.text(); c.integer();
        if (type == 1) p975_environment::settings(c);
        else if (type == 2) environments();
        else { auto count = c.integer(); if (count > 1024) return P975EnvironmentStatus::Invalid; for (std::uint32_t i = 0; i < count && c.valid; ++i) c.text(); }
    } else return P975EnvironmentStatus::Invalid;
    if (!c.complete()) return P975EnvironmentStatus::Invalid;
    if (unsupported) return P975EnvironmentStatus::Unsupported;
    converted.append(body.substr(copied));
    if (converted.size() > kP975EnvironmentBodyBudget) return P975EnvironmentStatus::CapacityExceeded;
    output.swap(converted); return P975EnvironmentStatus::Converted;
}
} // namespace magicstar::packet_adapters
