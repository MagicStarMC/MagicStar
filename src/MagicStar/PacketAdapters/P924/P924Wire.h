#pragma once

#include <bit>
#include <cstdint>
#include <string>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters::detail {

// Only fields using the legacy BlockPos helper use unsigned Y. Vector3i and
// subchunk centers still encode all components as signed VarInts.
inline void AppendP924BlockY(std::string& output, std::int32_t y) {
    wire::appendVarUInt32(output, std::bit_cast<std::uint32_t>(y));
}

inline void AppendSignedBlockY(std::string& output, std::uint32_t bits) {
    wire::appendVarUInt32(output, (bits << 1) ^ (0U - (bits >> 31)));
}

} // namespace magicstar::packet_adapters::detail
