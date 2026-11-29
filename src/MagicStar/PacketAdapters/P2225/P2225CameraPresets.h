#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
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

inline CameraPresetsStatus convertP2225CameraPresetsToP1001(std::string_view body, std::string& output) {
    using Status = CameraPresetsStatus;
    if (body.size() > 1024U * 1024U) { return Status::TooLarge; }
    detail::CameraCursor c(body);
    auto count = c.var32();
    if (!c.valid || count > 256 || count > (body.size() - c.offset) / 24) { return Status::Malformed; }
    std::string converted(body.substr(0, c.offset));
    bool unsupported = false;
    for (std::uint32_t i = 0; i < count && c.valid; ++i) {
        auto start = c.offset;
        (void)c.text();
        auto parent = c.text();
        for (unsigned field = 0; field < 6; ++field) { c.optionalFloats(1); }
        c.optionalBool();
        c.optionalFloats(2); c.optionalFloats(2); c.optionalBool();
        c.optionalFloats(1); c.optionalFloats(2); c.optionalFloats(3);
        for (unsigned field = 0; field < 3; ++field) { c.optionalFloats(1); }
        c.optionalEnum(1); c.optionalBool();
        if (c.boolean()) {
            if (c.boolean()) { c.text(); }
            // Native CameraAimAssist::TargetMode is a one-byte Angle/Distance enum.
            c.optionalEnum(1);
            c.optionalFloats(2); c.optionalFloats(1);
        }
        c.optionalEnum(4);
        if (!c.valid) { return Status::Malformed; }
        converted.append(body.substr(start, c.offset - start));
        // With no parent, the default inheritance switch has no rotation to inherit.
        if (c.boolean() && !parent.empty()) { unsupported = true; }
        if (c.boolean()) { c.floats(2); unsupported = true; }
    }
    if (!c.valid || c.offset != body.size()) { return Status::Malformed; }
    if (unsupported) { return Status::Unsupported; }
    output.swap(converted);
    return Status::Converted;
}
}
