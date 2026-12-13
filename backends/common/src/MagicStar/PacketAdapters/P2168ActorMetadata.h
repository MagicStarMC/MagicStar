#pragma once

#include <bitset>
#include <cstddef>
#include <cstdint>

#include "MagicStar/PacketAdapters/P2225ActorDataCodec.h"

namespace magicstar::packet_adapters::detail {

[[nodiscard]] inline P2225ActorDataConversionStatus ReadP2168ActorMetadataForP2225(
    StartGameCursor& cursor) {
    using Status = P2225ActorDataConversionStatus;
    constexpr std::size_t kP2168ActorDataKeyCount = 141;
    std::bitset<kP2168ActorDataKeyCount> seenKeys;
    const auto count = cursor.count(cursor.var32(), 4);
    if (count > seenKeys.size()) return Status::Unsupported;
    for (std::uint32_t index = 0; index < count && cursor.valid(); ++index) {
        P2225ActorMetadataEntry entry;
        const auto header = ReadP2225ActorMetadataHeader(cursor, entry);
        if (header != Status::Converted) return header;
        if (entry.key >= seenKeys.size()) return Status::Unsupported;
        if (seenKeys.test(entry.key)) return Status::Malformed;
        seenKeys.set(entry.key);

        if (entry.type == 5) {
            if (!ReadNetworkNbtCompound(cursor)) return Status::Malformed;
        } else {
            ReadP2225ActorMetadataValue(cursor, entry);
        }
        if (!cursor.valid()) return Status::Malformed;

        // CarryBlockRuntimeId and a nonempty display tile need a block binding.
        if (entry.type == 2 && (entry.key == 23 || (entry.key == 16 && entry.integer != 0)))
            return Status::Unsupported;
    }
    return cursor.valid() ? Status::Converted : Status::Malformed;
}

} // namespace magicstar::packet_adapters::detail
