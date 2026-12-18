#pragma once

#include <string>
#include <string_view>

namespace magicstar::tests::fixtures {

inline std::string equipmentItem(int heldItem) {
    if (!heldItem) return std::string(8, '\0');
    std::string body;
    body.push_back(static_cast<char>(heldItem));
    body.push_back(static_cast<char>(heldItem >> 8));
    body.append("\1\0\0\1\5\0\12", 7); // Count 1, stack ID -3, no block, 10 bytes of item data.
    body.append(10, '\0');
    return body;
}

inline std::string playerWithBlockSeat(std::string_view seat, std::string_view heldItem) {
    std::string body(16, 'a');
    body.append("\1p\x82\x01\0", 5);
    body.append("\0\0\x80\x3f\0\0\x80\x42\0\0\x40\xc0", 12); // Position (1, 64, -3).
    body.append(24, '\0');
    body.append(heldItem);
    body.append(16, '\0');
    body.append(seat);
    body.append("\3abc\10\0\0\0", 8);
    return body;
}

inline std::string playerWithBlockSeat(std::string_view seat, int heldItem = 883) {
    return playerWithBlockSeat(seat, equipmentItem(heldItem));
}

inline std::string blockSeat(char pose) {
    return std::string("\1\2\4\6", 4) + std::string(20, '\0') + pose;
}

} // namespace magicstar::tests::fixtures
