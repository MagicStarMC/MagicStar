#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include <bit>
#include <cmath>

namespace magicstar::packet_adapters {
enum class CameraPresetsStatus { Converted, Malformed, Unsupported, TooLarge };
namespace detail {
class CameraCursor {
public:
    explicit CameraCursor(std::string_view body) : bytes(body) {}
    std::string_view take(std::size_t count) {
        if (!valid || count > bytes.size() - offset) { valid = false; return {}; }
        auto span = bytes.substr(offset, count); offset += count; return span;
    }
    std::uint32_t var32() {
        if (!valid) { return 0; }
        auto value = wire::readVarUInt<std::uint32_t>(bytes, offset);
        if (!value) { valid = false; return 0; }
        return *value;
    }
    unsigned byte() { auto span = take(1); return span.empty() ? 0 : static_cast<unsigned char>(span[0]); }
    bool boolean() { auto value = byte(); if (value > 1) { valid = false; } return value != 0; }
    std::string_view text() { auto count = var32(); return take(count); }
    void floats(unsigned count) {
        for (unsigned i = 0; i < count && valid; ++i) {
            auto span = take(4);
            if (valid && !std::isfinite(std::bit_cast<float>(wire::little32(span)))) { valid = false; }
        }
    }
    void optionalFloats(unsigned count) { if (boolean()) { floats(count); } }
    void optionalBool() { if (boolean()) { (void)boolean(); } }
    void optionalEnum(unsigned maximum) { if (boolean() && byte() > maximum) { valid = false; } }
    std::string_view bytes;
    std::size_t offset = 0;
    bool valid = true;
};
}

inline CameraPresetsStatus ProjectCameraPresets(int host, int protocol, std::string_view body, std::string& output) {
    using Status = CameraPresetsStatus;
    if (body.size() > 1024U * 1024U) { return Status::TooLarge; }
    detail::CameraCursor c(body);
    auto count = c.var32();
    if (!c.valid || count > 256 || count > (body.size() - c.offset) / (host >= 2193 ? 24 : 22))
        return Status::Malformed;
    std::string converted(body.substr(0, c.offset));
    bool unsupported = false;
    for (std::uint32_t i = 0; i < count && c.valid; ++i) {
        auto start = c.offset;
        const auto since = [&](int introduced) {
            if (c.valid && protocol >= introduced) converted.append(body.substr(start, c.offset - start));
            start = c.offset;
        };
        const auto name = c.text();
        auto parent = c.text();
        for (unsigned field = 0; field < 5; ++field) { c.optionalFloats(1); }
        since(618);
        c.optionalFloats(1); c.optionalBool();
        since(729);
        c.optionalFloats(2); c.optionalFloats(2); c.optionalBool();
        since(748);
        c.optionalFloats(1); // Tracking radius precedes the older view offset.
        since(766);
        c.optionalFloats(2);
        since(712);
        c.optionalFloats(3);
        since(729);
        c.optionalFloats(1);
        since(712);
        c.optionalFloats(1); c.optionalFloats(1);
        since(776);
        c.optionalEnum(1); c.optionalBool();
        since(618);
        // AlignTargetAndCameraForward was optional only in these layouts.
        if (protocol >= 748 && protocol < 818) {
            if (protocol >= 786 && name == "minecraft:fixed_boom") converted.push_back(1);
            converted.push_back(0);
        }
        if (c.boolean()) {
            if (c.boolean()) { c.text(); }
            const auto mode = c.offset;
            c.optionalEnum(1);
            // The 1.21 aim-assist target mode is little-endian int32 instead of a byte.
            if (protocol >= 766 && protocol <= 860 && c.valid && c.offset == mode + 2) {
                since(766);
                converted.append(3, '\0');
            }
            c.optionalFloats(2); c.optionalFloats(1);
        }
        since(766);
        c.optionalEnum(4);
        if (!c.valid) { return Status::Malformed; }
        since(800);
        if (host >= 2193) {
            // With no parent, the default inheritance switch has no rotation to inherit.
            if (c.boolean() && !parent.empty() && protocol < 2193) unsupported = true;
            if (c.boolean()) {
                c.floats(2);
                if (protocol < 2193) unsupported = true;
            }
            since(2193);
        } else if (protocol >= 2193) {
            // 26.50 stock presets inherit rotation and have no initial override.
            converted.append("\x01\0", 2);
        }
    }
    if (!c.valid || c.offset != body.size()) { return Status::Malformed; }
    if (unsupported) { return Status::Unsupported; }
    output.swap(converted);
    return Status::Converted;
}

inline CameraPresetsStatus ConvertP2225CameraPresetsToLegacy(int protocol, std::string_view body, std::string& output) {
    if (!P121ReadinessBit(protocol) && protocol != 924 && protocol != 944 && protocol != 975 && protocol != 1001)
        return CameraPresetsStatus::Unsupported;
    return ProjectCameraPresets(2225, protocol, body, output);
}

inline CameraPresetsStatus convertP2225CameraPresetsToP1001(std::string_view body, std::string& output) {
    return ConvertP2225CameraPresetsToLegacy(1001, body, output);
}
}
