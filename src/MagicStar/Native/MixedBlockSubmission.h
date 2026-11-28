#pragma once

#include "MagicStar/Common/PacketCursor.h"

#include <cstdint>
#include <string_view>

namespace magicstar::native {

class MixedBlockSubmission {
public:
    struct Submission {
        std::uint64_t sequence{};
        std::int32_t x{};
        std::int32_t y{};
        std::int32_t z{};
        std::uint32_t runtimeId{};
        std::uint32_t flags{};
        std::uint32_t layer{};
    };

    Submission p2168;
    Submission p2193;

    void submitted2168(std::uint64_t sequence, std::string_view body) noexcept {
        submitted(p2168, sequence, body);
    }

    void submitted2193(std::uint64_t sequence, std::string_view body) noexcept {
        submitted(p2193, sequence, body);
    }

    [[nodiscard]] bool complete() const noexcept {
        return valid_ && p2168.sequence != 0 && p2193.sequence != 0 && p2168.sequence != p2193.sequence &&
               p2168.x == p2193.x && p2168.y == p2193.y && p2168.z == p2193.z &&
               p2168.flags == p2193.flags && p2168.layer == p2193.layer;
    }

private:
    void submitted(Submission& target, std::uint64_t sequence, std::string_view body) noexcept {
        if (sequence == 0 || target.sequence != 0) {
            valid_ = false;
            return;
        }
        packet_adapters::detail::PacketCursor cursor(body);
        const Submission decoded{
            sequence, cursor.signed32(), cursor.signed32(), cursor.signed32(),
            cursor.var32(), cursor.var32(), cursor.var32(),
        };
        if (!cursor.finished()) {
            valid_ = false;
            return;
        }
        target = decoded;
    }

    bool valid_ = true;
};

} // namespace magicstar::native
