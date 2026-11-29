#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P2225/P2225Diagnostics.h"
#include "MagicStar/PacketAdapters/P2225/P2225Disconnect.h"
#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ValidateP2193Disconnect(std::string_view body) {
    constexpr std::int32_t kUnsupportedTransport = 149;
    return detail::ValidateNativeDisconnectBody(body, kUnsupportedTransport);
}

[[nodiscard]] inline bool ValidateP2193PlayerLocation(std::string_view body) {
    std::size_t offset = 0;
    // The tracked actor can differ from the receiving player.
    if (!wire::readVarUInt<std::uint64_t>(body, offset)) return false;
    detail::P2225InventoryCursor cursor(body.substr(offset));
    const auto variant = cursor.var32();
    if (variant > 1 || cursor.signed32() != static_cast<std::int32_t>(variant)) return false;
    if (variant == 0) cursor.take(3 * 4);
    return cursor.finished();
}

[[nodiscard]] inline bool ConvertP2193DiagnosticsToP2225(
    std::string_view body, std::string& target) {
    constexpr std::size_t kBodyBudget = 1024 * 1024;
    constexpr std::size_t kVectorBytes = 3 * 4;
    // Shared memory category ordinals reach Gameface_Layout. 2225 added Executable.
    constexpr std::uint8_t kLastP2193MemoryCategory = 109;
    // The target carries at least one extra byte for system category presence.
    if (body.size() >= kBodyBudget) return false;

    detail::P2225InventoryCursor cursor(body);
    cursor.take(detail::kDiagnosticsTimingBytes);
    const auto memory_count = cursor.var32();
    if (!cursor.countFits(memory_count, 1 + 8)) return false;
    for (std::uint32_t record = 0; record < memory_count; ++record) {
        if (cursor.byte() > kLastP2193MemoryCategory) return false;
        cursor.take(8);
    }

    const auto entity_count = cursor.var32();
    if (!cursor.countFits(entity_count, 3 + detail::kDiagnosticsEntityTimingBytes + kVectorBytes) ||
        entity_count > (kBodyBudget - body.size() - 1) / 2) return false;

    std::string converted;
    converted.reserve(body.size() + 2 * entity_count + 1);
    std::size_t copied = 0;
    const auto markPresent = [&] {
        const auto end = cursor.offset();
        converted.append(body.substr(copied, end - copied));
        converted.push_back('\1');
        copied = end;
    };
    for (std::uint32_t record = 0; record < entity_count; ++record) {
        detail::ReadDiagnosticsEntityTimingPrefix(cursor);
        markPresent();
        cursor.take(kVectorBytes);
        markPresent();
        cursor.slice();
        if (!cursor.valid()) return false;
    }

    if (!detail::ReadDiagnosticsNamedRecords(cursor, detail::kDiagnosticsSystemTimingBytes))
        return false;

    // 2193 always sends the category list, even when it has no entries.
    markPresent();
    if (!detail::ReadDiagnosticsNamedRecords(cursor, detail::kDiagnosticsSystemCategoryBytes))
        return false;

    if (!detail::ReadDiagnosticsWhiskerScopes(cursor) || !cursor.finished()) return false;

    converted.append(body.substr(copied));
    target.swap(converted);
    return true;
}

} // namespace magicstar::packet_adapters
