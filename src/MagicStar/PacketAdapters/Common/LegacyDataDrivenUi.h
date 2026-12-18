#pragma once

#include "MagicStar/Common/PacketCursor.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters {

[[nodiscard]] constexpr bool HasLegacyDataDrivenScreen(int protocol) {
    return protocol == 924 || protocol == 944 || protocol == 975 || protocol == 1001;
}

[[nodiscard]] inline bool ProjectLegacyDataDrivenScreen(
    int protocol, std::uint32_t id, std::string_view body, std::string& output
) {
    if (!HasLegacyDataDrivenScreen(protocol)) return false;
    detail::PacketCursor cursor(body);
    auto size = body.size();
    switch (id) {
    case 333: {
        if (cursor.readString().size() > 500) return false;
        if (protocol == 924) size = cursor.offset();
        cursor.skip(4); // Form ID
        if (cursor.boolean()) {
            // 924 cannot bind a screen to a particular data instance.
            if (protocol == 924) return false;
            cursor.skip(4);
        }
        break;
    }
    case 334:
        if (cursor.boolean()) {
            // Turning a targeted close into CloseAll would dismiss unrelated forms.
            if (protocol == 924) return false;
            cursor.skip(4);
        }
        if (protocol == 924) size = 0;
        break;
    case 335:
        break;
    case 336: {
        if (cursor.byte() > 4) return false;
        cursor.string();
        cursor.string();
        cursor.string();
        const auto count = cursor.count(cursor.var32(), 1);
        for (std::uint32_t i = 0; i < count && cursor.valid(); ++i) cursor.string();
        cursor.var64();
        cursor.var64();
        cursor.boolean();
        break;
    }
    default:
        return false;
    }
    if (!cursor.finished()) return false;
    output.assign(body.substr(0, size));
    return true;
}

} // namespace magicstar::packet_adapters
