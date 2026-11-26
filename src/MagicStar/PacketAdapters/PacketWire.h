#pragma once

#include "MagicStar/Common/VarUInt.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters::wire {

template <typename UInt>
[[nodiscard]] inline std::optional<UInt> readVarUInt(std::string_view bytes, std::size_t& offset) {
    const auto decoded = binary::decodeVarUInt<UInt>(bytes, offset);
    if (!decoded.valid) return std::nullopt;
    return decoded.value;
}

template <unsigned Bits>
[[nodiscard]] inline std::optional<std::string_view> readBitset(std::string_view bytes, std::size_t& offset) {
    static_assert(Bits > 0);
    auto start = offset;
    for (unsigned shift = 0; shift < Bits; shift += 7) {
        if (offset >= bytes.size()) {
            return std::nullopt;
        }
        auto byte = static_cast<std::uint8_t>(bytes[offset++]);
        auto payload = static_cast<unsigned>(byte & 0x7fU);
        if (Bits - shift < 7 && payload >= (1U << (Bits - shift))) {
            return std::nullopt;
        }
        if ((byte & 0x80U) == 0) {
            if (shift != 0 && payload == 0) {
                return std::nullopt;
            }
            return bytes.substr(start, offset - start);
        }
    }
    return std::nullopt;
}

// Callers validate the fixed-width span before using this internal scalar primitive.
[[nodiscard]] inline std::uint32_t little32(std::string_view bytes) {
    std::uint32_t value = 0;
    for (unsigned index = 0; index < 4; ++index) {
        value |= static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[index])) << (index * 8);
    }
    return value;
}

inline void appendVarUInt32(std::string& bytes, std::uint32_t value) {
    binary::appendVarUInt(bytes, value);
}

} // namespace magicstar::packet_adapters::wire
