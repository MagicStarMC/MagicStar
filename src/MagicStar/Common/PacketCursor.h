#pragma once

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace magicstar::packet_adapters::detail {

class PacketCursor {
public:
    explicit PacketCursor(std::string_view body) : mBody(body) {}

    [[nodiscard]] bool valid() const { return mValid; }
    [[nodiscard]] bool finished() const { return mValid && mOffset == mBody.size(); }
    [[nodiscard]] std::size_t offset() const { return mOffset; }

    void skip(std::size_t length) {
        if (!mValid || length > mBody.size() - mOffset) {
            mValid = false;
            return;
        }
        mOffset += length;
    }

    std::uint8_t byte() {
        if (!mValid || mOffset == mBody.size()) {
            mValid = false;
            return 0;
        }
        return static_cast<std::uint8_t>(mBody[mOffset++]);
    }

    bool boolean() {
        auto value = byte();
        if (value > 1) {
            mValid = false;
        }
        return value == 1;
    }

    void booleans(std::size_t count) {
        for (std::size_t index = 0; index < count; ++index) {
            (void)boolean();
        }
    }

    std::uint32_t var32() { return static_cast<std::uint32_t>(unsignedVar(32)); }
    void var64() { (void)unsignedVar(64); }

    std::int32_t signed32() {
        auto value = var32();
        return std::bit_cast<std::int32_t>((value >> 1) ^ (0U - (value & 1U)));
    }

    void vars(std::size_t count) {
        for (std::size_t index = 0; index < count; ++index) {
            (void)var32();
        }
    }

    void string() { skip(var32()); }

    void finiteFloat() {
        auto bits = little32();
        if (!std::isfinite(std::bit_cast<float>(bits))) {
            mValid = false;
        }
    }

    std::uint32_t little32() {
        std::uint32_t value = 0;
        for (unsigned shift = 0; shift < 32; shift += 8) {
            value |= static_cast<std::uint32_t>(byte()) << shift;
        }
        return value;
    }

    // Every selected repeated element consumes at least minimumBytes bytes.
    std::uint32_t count(std::uint32_t value, std::size_t minimumBytes) {
        if (!mValid || value > (mBody.size() - mOffset) / minimumBytes) {
            mValid = false;
            return 0;
        }
        return value;
    }

    void invalidate() { mValid = false; }

private:
    std::uint64_t unsignedVar(unsigned bits) {
        std::uint64_t value = 0;
        for (unsigned shift = 0; shift < bits; shift += 7) {
            auto next = byte();
            auto payload = static_cast<std::uint64_t>(next & 0x7fU);
            if (!mValid || (bits - shift < 7 && payload >= (std::uint64_t{1} << (bits - shift)))) {
                mValid = false;
                return 0;
            }
            value |= payload << shift;
            if ((next & 0x80U) == 0) {
                if (shift != 0 && payload == 0) {
                    mValid = false;
                }
                return value;
            }
        }
        mValid = false;
        return 0;
    }

    std::string_view mBody;
    std::size_t mOffset = 0;
    bool mValid = true;
};

using StartGameCursor = PacketCursor;

} // namespace magicstar::packet_adapters::detail
