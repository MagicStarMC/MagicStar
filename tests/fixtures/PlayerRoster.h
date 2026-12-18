#pragma once

#include "MagicStar/PacketAdapters/Common/StartGameSnapshot.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace magicstar::tests::fixtures {

struct RosterPlayer {
    char uuidByte;
    std::int64_t unique;
    std::string_view name;

    std::string uuid() const { return std::string(16, uuidByte); }

    std::string rosterAdd(std::string_view skinTrust = {}, std::uint32_t baseArgb = 0) const {
        using namespace std::string_literals;
        packet_adapters::detail::StartGameWriter entry;
        entry.bytes = "\1\0"s + uuid();
        entry.varSigned64(unique);
        entry.string(name);
        entry.bytes += "\1x\1p\1q"s;
        entry.little32(8); // Both players are serialized as Win32 by BDS.
        entry.bytes.append(27, '\0');
        entry.little32(baseArgb);
        entry.bytes.append(7, '\0');
        entry.string(skinTrust);
        entry.string({});
        entry.bytes.append(3, '\0');
        return entry.bytes + "\x11\x22\x33\x44";
    }

    std::string rosterRemove() const { return std::string("\0\1", 2) + uuid(); }
};

inline constexpr RosterPlayer visitor{'a', -99, "player"};
inline constexpr RosterPlayer resident{'b', 1, "host"};

} // namespace magicstar::tests::fixtures
