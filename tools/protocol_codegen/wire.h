#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>

namespace magicstar::protocol::codegen {

namespace wire = magicstar::packet_adapters::wire;
inline constexpr std::size_t body_limit = 4096;

class Reader {
public:
    explicit Reader(std::string_view body) : body_(body) {}

    template <class T, bool Big = false>
    bool fixed(T& value) {
        using U = std::make_unsigned_t<T>;
        if (body_.size() - offset_ < sizeof(T)) return false;
        U bits{};
        for (unsigned i = 0; i < sizeof(T); ++i) {
            const auto shift = Big ? sizeof(T) - 1 - i : i;
            bits |= static_cast<U>(static_cast<unsigned char>(body_[offset_++])) << (8 * shift);
        }
        value = std::bit_cast<T>(bits);
        return true;
    }

    bool boolean(bool& value) {
        std::uint8_t raw{};
        if (!fixed(raw) || raw > 1) return false;
        value = raw != 0;
        return true;
    }

    bool floating(float& value) {
        std::uint32_t bits{};
        if (!fixed(bits)) return false;
        value = std::bit_cast<float>(bits);
        return std::isfinite(value);
    }

    template <class T>
    bool compressed(T& value) {
        using U = std::make_unsigned_t<T>;
        auto raw = wire::readVarUInt<U>(body_, offset_);
        if (!raw) return false;
        if constexpr (std::is_signed_v<T>) value = std::bit_cast<T>(static_cast<U>((*raw >> 1) ^ (U{0} - (*raw & 1))));
        else value = *raw;
        return true;
    }

    bool finished() const { return offset_ == body_.size(); }

private:
    std::string_view body_;
    std::size_t offset_{};
};

class Writer {
public:
    std::string body;

    template <class T, bool Big = false>
    bool fixed(T value) {
        auto bits = std::bit_cast<std::make_unsigned_t<T>>(value);
        for (unsigned i = 0; i < sizeof(T); ++i) {
            const auto shift = Big ? sizeof(T) - 1 - i : i;
            body.push_back(static_cast<char>((bits >> (8 * shift)) & 0xff));
        }
        return true;
    }

    bool boolean(bool value) { return fixed(static_cast<std::uint8_t>(value)); }
    bool floating(float value) { return std::isfinite(value) && fixed(std::bit_cast<std::uint32_t>(value)); }

    template <class T>
    bool compressed(T value) {
        using U = std::make_unsigned_t<T>;
        auto bits = std::bit_cast<U>(value);
        if constexpr (std::is_signed_v<T>) bits = (bits << 1) ^ (U{0} - (bits >> (sizeof(T) * 8 - 1)));
        magicstar::binary::appendVarUInt(body, bits);
        return true;
    }
};

} // namespace magicstar::protocol::codegen
