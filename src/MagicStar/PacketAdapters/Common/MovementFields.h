#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

#include <array>
#include <bit>
#include <string>

namespace magicstar::packet_adapters::detail {

// Nine complete 7-bit wire groups fit in one word. The last group holds
// flags 63–65, including the bit that cannot be sent to bitset clients.
struct MovementFlags {
    static constexpr unsigned count = 66;
    std::uint64_t lower{};
    std::uint32_t upper{};

    bool operator[](unsigned index) const {
        return index < 63 ? (lower >> index) & 1U : (upper >> (index - 63)) & 1U;
    }
    void set(unsigned index) {
        if (index < 63) lower |= std::uint64_t{1} << index;
        else upper |= 1U << (index - 63);
    }
    void clearBlockActions() { lower &= ~(std::uint64_t{1} << 35); }

    bool write(int host, std::string& frame) const {
        if (host <= 1001) {
            if ((*this)[65]) return false;
            if (!upper) binary::appendVarUInt(frame, lower);
            else {
                for (unsigned shift = 0; shift < 63; shift += 7)
                    frame.push_back(static_cast<char>(((lower >> shift) & 127) | 128));
                frame.push_back(static_cast<char>(upper));
            }
        } else {
            if (host == 2168) frame.push_back(1);
            frame.push_back(static_cast<char>(std::popcount(lower) + std::popcount(upper)));
            for (auto bits = lower; bits; bits &= bits - 1)
                frame.push_back(static_cast<char>(std::countr_zero(bits) << 1));
            for (auto bits = upper; bits; bits &= bits - 1)
                wire::appendVarUInt32(frame, (63U + std::countr_zero(bits)) << 1);
        }
        return true;
    }
};

// All byte ranges are borrowed from one validated input tick. Nested item
// operations are independently projected for the destination before encoding.
struct MovementFields {
    std::string_view position;
    MovementFlags flags;
    std::uint32_t input;
    std::uint32_t play;
    std::uint32_t model;
    std::string_view angles;
    std::string_view tickAndDelta;
    std::array<std::string_view, 5> optional;
    std::string_view tail;

    bool write(int host, std::string& frame) const {
        frame.append(position);
        if (!flags.write(host, frame)) return false;
        wire::appendVarUInt32(frame, input);
        wire::appendVarUInt32(frame, play);
        wire::appendVarUInt32(frame, host <= 1001 ? model : model << 1);
        frame.append(angles);
        frame.append(tickAndDelta);
        for (unsigned field = 0; field < optional.size(); ++field) {
            const auto value = optional[field];
            if (host >= 2168) {
                if (host == 2168) frame.push_back(1);
                frame.push_back(static_cast<char>(!value.empty()));
            } else if (field == 2 && !value.empty()) {
                // StopBreak on the bitset wire consists solely of its action ID.
                std::size_t offset = 0;
                const auto count = wire::readVarUInt<std::uint32_t>(value, offset);
                if (!count) return false;
                wire::appendVarUInt32(frame, *count << 1);
                for (std::uint32_t i = 0; i < *count; ++i) {
                    const auto begin = offset;
                    const auto action = wire::readVarUInt<std::uint32_t>(value, offset);
                    if (!action) return false;
                    for (unsigned part = 0; part < 4; ++part)
                        if (!wire::readVarUInt<std::uint32_t>(value, offset)) return false;
                    if (*action == 4) frame.push_back(4);
                    else frame.append(value.substr(begin, offset - begin));
                }
                if (offset != value.size()) return false;
                continue;
            }
            frame.append(value);
        }
        frame.append(tail);
        return true;
    }
};

} // namespace magicstar::packet_adapters::detail
