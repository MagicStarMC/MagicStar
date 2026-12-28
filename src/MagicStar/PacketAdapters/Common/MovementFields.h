#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

#include <algorithm>
#include <array>
#include <span>
#include <string>

namespace magicstar::packet_adapters::detail {

// All byte ranges are borrowed from one validated input tick. Nested item
// operations are independently projected for the destination before encoding.
struct MovementFields {
    std::string_view position;
    std::span<const bool> flags;
    std::uint32_t input;
    std::uint32_t play;
    std::uint32_t model;
    std::string_view angles;
    std::string_view tickAndDelta;
    std::array<std::string_view, 5> optional;
    std::string_view tail;

    bool write(int host, std::string& frame) const {
        frame.append(position);
        if (host <= 1001) {
            if (flags.size() > 65 && flags[65]) return false;
            std::array<unsigned char, 10> mask{};
            unsigned last = 0;
            for (unsigned i = 0; i < flags.size(); ++i) {
                if (!flags[i]) continue;
                last = i / 7;
                mask[last] |= static_cast<unsigned char>(1U << (i % 7));
            }
            for (unsigned i = 0; i <= last; ++i)
                frame.push_back(static_cast<char>(mask[i] | (i < last ? 128 : 0)));
        } else {
            if (host == 2168) frame.push_back(1);
            wire::appendVarUInt32(frame, static_cast<std::uint32_t>(std::ranges::count(flags, true)));
            for (unsigned i = 0; i < flags.size(); ++i)
                if (flags[i]) wire::appendVarUInt32(frame, i << 1);
        }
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
