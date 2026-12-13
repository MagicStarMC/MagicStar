#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>

namespace magicstar::binary {

template <typename UInt>
struct VarUIntRead {
    UInt value{};
    bool valid = false;
};

template <typename UInt>
[[nodiscard]] constexpr VarUIntRead<UInt> decodeVarUInt(std::string_view bytes, std::size_t& offset) {
    static_assert(std::is_unsigned_v<UInt> && (sizeof(UInt) == 4 || sizeof(UInt) == 8));
    constexpr unsigned bits = std::numeric_limits<UInt>::digits;
    UInt value = 0;
    for (unsigned shift = 0; shift < bits; shift += 7) {
        if (offset >= bytes.size()) return {};
        const auto byte = static_cast<std::uint8_t>(bytes[offset++]);
        const auto payload = static_cast<UInt>(byte & 0x7fU);
        if (bits - shift < 7 && payload >= (UInt{1} << (bits - shift))) return {};
        value |= payload << shift;
        if ((byte & 0x80U) == 0) {
            // A redundant final group still supplies the cursor's accumulated value.
            return {value, shift == 0 || payload != 0};
        }
    }
    return {};
}

template <typename UInt>
inline void appendVarUInt(std::string& bytes, UInt value) {
    static_assert(std::is_unsigned_v<UInt> && (sizeof(UInt) == 4 || sizeof(UInt) == 8));
    while (value >= 0x80U) {
        bytes.push_back(static_cast<char>((value & 0x7fU) | 0x80U));
        value >>= 7;
    }
    bytes.push_back(static_cast<char>(value));
}

} // namespace magicstar::binary
