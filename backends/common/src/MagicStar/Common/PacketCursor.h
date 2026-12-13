#pragma once

#include "MagicStar/Common/VarUInt.h"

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

    std::uint32_t var32() { return unsignedVar<std::uint32_t>(); }
    std::uint64_t var64() { return unsignedVar<std::uint64_t>(); }

    std::int32_t signed32() {
        auto value = var32();
        return std::bit_cast<std::int32_t>((value >> 1) ^ (0U - (value & 1U)));
    }

    std::int64_t signed64() {
        auto value = var64();
        return std::bit_cast<std::int64_t>((value >> 1) ^ (std::uint64_t{0} - (value & 1U)));
    }

    void vars(std::size_t count) {
        for (std::size_t index = 0; index < count; ++index) {
            (void)var32();
        }
    }

    void string() { skip(var32()); }

    std::string_view readBytes(std::size_t length) {
        auto start = mOffset;
        skip(length);
        return mValid ? mBody.substr(start, length) : std::string_view{};
    }

    std::string_view readString() { return readBytes(var32()); }

    float finiteFloat() {
        auto value = std::bit_cast<float>(little32());
        if (!std::isfinite(value)) {
            mValid = false;
        }
        return value;
    }

    std::uint16_t little16() { return little<std::uint16_t>(); }
    std::uint32_t little32() { return little<std::uint32_t>(); }
    std::uint64_t little64() { return little<std::uint64_t>(); }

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
    template <typename UInt>
    UInt little() {
        UInt value = 0;
        for (unsigned index = 0; index < sizeof(value); ++index) {
            value |= static_cast<UInt>(static_cast<UInt>(byte()) << (index * 8));
        }
        return value;
    }

    template <typename UInt>
    UInt unsignedVar() {
        if (!mValid) return 0;
        const auto decoded = binary::decodeVarUInt<UInt>(mBody, mOffset);
        mValid = decoded.valid;
        return decoded.value;
    }

    std::string_view mBody;
    std::size_t mOffset = 0;
    bool mValid = true;
};

using StartGameCursor = PacketCursor;

} // namespace magicstar::packet_adapters::detail
