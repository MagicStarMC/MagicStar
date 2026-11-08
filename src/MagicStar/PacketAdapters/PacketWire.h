#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>

namespace magicstar::packet_adapters::wire {

template <typename UInt>
[[nodiscard]] inline std::optional<UInt> readVarUInt(std::string_view bytes, std::size_t& offset) {
    static_assert(std::is_unsigned_v<UInt> && (sizeof(UInt) == 4 || sizeof(UInt) == 8));
    constexpr unsigned bits = std::numeric_limits<UInt>::digits;
    UInt value = 0;
    for (unsigned shift = 0; shift < bits; shift += 7) {
        if (offset >= bytes.size()) {
            return std::nullopt;
        }
        auto byte = static_cast<std::uint8_t>(bytes[offset++]);
        auto payload = static_cast<UInt>(byte & 0x7fU);
        if (bits - shift < 7 && payload >= (UInt{1} << (bits - shift))) {
            return std::nullopt;
        }
        value |= payload << shift;
        if ((byte & 0x80U) == 0) {
            if (shift != 0 && payload == 0) {
                return std::nullopt;
            }
            return value;
        }
    }
    return std::nullopt;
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
    while (value >= 0x80U) {
        bytes.push_back(static_cast<char>((value & 0x7fU) | 0x80U));
        value >>= 7;
    }
    bytes.push_back(static_cast<char>(value));
}

} // namespace magicstar::packet_adapters::wire
