#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters {

enum class P1001DiagnosticsStatus { Converted, Invalid, CapacityExceeded };
inline constexpr std::size_t kDiagnosticsFrameBudget = 1024U * 1024U;

[[nodiscard]] inline P1001DiagnosticsStatus convertP1001DiagnosticsFrameToP975(
    std::string_view frame,
    std::string& output
) {
    if (frame.size() > kDiagnosticsFrameBudget) { return P1001DiagnosticsStatus::CapacityExceeded; }
    std::size_t offset = 0;
    auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 315 || frame.size() - offset < 36) {
        return P1001DiagnosticsStatus::Invalid;
    }
    for (unsigned scalar = 0; scalar < 9; ++scalar) {
        if ((wire::little32(frame.substr(offset, 4)) & 0x7f800000U) == 0x7f800000U) {
            return P1001DiagnosticsStatus::Invalid;
        }
        offset += 4;
    }
    auto skip = [&](std::size_t size) {
        if (size > frame.size() - offset) { return false; }
        offset += size;
        return true;
    };
    auto skipString = [&]() {
        auto size = wire::readVarUInt<std::uint32_t>(frame, offset);
        return size && skip(*size);
    };
    auto memoryCount = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!memoryCount || *memoryCount > (frame.size() - offset) / 9 || !skip(static_cast<std::size_t>(*memoryCount) * 9)) {
        return P1001DiagnosticsStatus::Invalid;
    }
    auto entityCount = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!entityCount || *entityCount > (frame.size() - offset) / 11) { return P1001DiagnosticsStatus::Invalid; }
    for (std::uint32_t entity = 0; entity < *entityCount; ++entity) {
        if (!skipString() || !skipString() || !skip(9)) { return P1001DiagnosticsStatus::Invalid; }
    }
    auto systemCount = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!systemCount || *systemCount > (frame.size() - offset) / 18) { return P1001DiagnosticsStatus::Invalid; }
    for (std::uint32_t system = 0; system < *systemCount; ++system) {
        if (!skipString() || !skip(17)) { return P1001DiagnosticsStatus::Invalid; }
    }
    auto nativeEnd = offset;
    auto scopeCount = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!scopeCount || *scopeCount > (frame.size() - offset) / 26) { return P1001DiagnosticsStatus::Invalid; }
    for (std::uint32_t scope = 0; scope < *scopeCount; ++scope) {
        if (!skipString() || !skipString() || !skip(24)) { return P1001DiagnosticsStatus::Invalid; }
    }
    if (offset != frame.size()) { return P1001DiagnosticsStatus::Invalid; }
    // Older BDS has no profiler-scope field; retain every supported diagnostic byte after validating the extension.
    std::string converted(frame.substr(0, nativeEnd));
    output.swap(converted);
    return P1001DiagnosticsStatus::Converted;
}

} // namespace magicstar::packet_adapters
