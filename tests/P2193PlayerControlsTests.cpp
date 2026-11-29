#include "MagicStar/PacketAdapters/P2193/P2193PlayerControls.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace std::string_view_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct ControlBody {
    std::uint32_t id;
    std::string_view body;
};

} // namespace

void runP2193PlayerControlsTests() {
    using namespace packet_adapters;

    constexpr std::uint64_t runtime = 1099511627785;
    constexpr auto creditsStart = "\x89\x80\x80\x80\x80\x20\0"sv;
    constexpr auto creditsEnd = "\x89\x80\x80\x80\x80\x20\2"sv;
    constexpr auto mapRequest = "\xa9\xb4\xde\x75\1\0\0\0\xd4\xc3\xb2\xa1\xff\x3f"sv;
    constexpr ControlBody requests[] = {
        {34, "\x1d\x80\x05\xfe\xff\xff\xff\x0f\1\xff"sv},
        {35, "\0\0\0\0\0\xff\xff\xff\x09\1"sv},
        {48, "\4\0\1"sv},
        {64, "\1\0"sv},
        {68, mapRequest},
        {75, creditsEnd},
        {139, "\4"sv},
        {140, "\x1e/gamerule showcoordinates true\1"sv},
        {141, "\x1b\x7f\x36"sv},
        {306, "\xef\xff\xff\xff\x40\0\0\0\x1d\0\0\0\x08\1"sv},
    };
    for (const auto& [id, body] : requests) {
        require(IsP2193PlayerControlRequest(id) &&
                    ValidateP2193PlayerControlRequest(id, body, runtime),
                "the native player control request must be admitted");
        require(!ValidateP2193PlayerControlRequest(id, body.substr(0, body.size() - 1), runtime) &&
                    !ValidateP2193PlayerControlRequest(id, std::string(body) + '\0', runtime),
                "the request must consume its entire body");
    }

    require(!ValidateP2193PlayerControlRequest(75, creditsStart, runtime) &&
                !ValidateP2193PlayerControlRequest(75, creditsEnd, runtime + 1) &&
                !ValidateP2193PlayerControlRequest(75, "\0\2"sv, 0),
            "the credits completion belongs to the bound runtime");
    require(!ValidateP2193PlayerControlRequest(64, "\0\0"sv, runtime) &&
                !ValidateP2193PlayerControlRequest(64, "\4\0"sv, runtime) &&
                !ValidateP2193PlayerControlRequest(139, "\6"sv, runtime) &&
                !ValidateP2193PlayerControlRequest(139, "\1"sv, runtime),
            "player request action values must have a supported meaning");
    require(!ValidateP2193PlayerControlRequest(48, "\4\0\2"sv, runtime) &&
                !ValidateP2193PlayerControlRequest(140, "\0\2"sv, runtime) &&
                !ValidateP2193PlayerControlRequest(306, "\xef\xff\xff\xff\x40\0\0\0\x1d\0\0\0\x09\1"sv, runtime),
            "boolean fields and crafter slot indices must be valid");

    auto outOfRangePixel = std::string(mapRequest);
    outOfRangePixel[outOfRangePixel.size() - 1] = '\x40';
    require(!ValidateP2193PlayerControlRequest(68, outOfRangePixel, runtime),
            "the pixel index must fit the map dimensions");
    auto fullMap = std::string("\1\0\x40\0\0"sv) + std::string(128 * 128 * 6, '\0');
    require(ValidateP2193PlayerControlRequest(68, fullMap, runtime),
            "a map request can hold all 16384 pixels independently of player runtime");
    fullMap[1] = '\1';
    fullMap.append(6, '\0');
    require(!ValidateP2193PlayerControlRequest(68, fullMap, runtime),
            "the map request cannot exceed the 2193 pixel capacity");

    constexpr ControlBody notifications[] = {
        {64, "\0\0"sv},
        {64, "\3\0"sv},
        {75, creditsStart},
        {75, creditsEnd},
        {139, "\0"sv},
        {139, "\2"sv},
        {139, "\4"sv},
        {155, "\1\x0c" "loading\0step"sv},
    };
    for (const auto& [id, body] : notifications) {
        require(IsP2193PlayerControlNotification(id) &&
                    ValidateP2193PlayerControlNotification(id, body, runtime),
                "the trusted notification must retain its native body");
        require(!ValidateP2193PlayerControlNotification(id, body.substr(0, body.size() - 1), runtime) &&
                    !ValidateP2193PlayerControlNotification(id, std::string(body) + '\0', runtime),
                "the notification must consume its entire body");
    }
    require(!IsP2193PlayerControlRequest(155) &&
                !ValidateP2193PlayerControlRequest(155, "\0\0"sv, runtime) &&
                !IsP2193PlayerControlNotification(34) &&
                !ValidateP2193PlayerControlNotification(34, requests[0].body, runtime),
            "the adapter must enforce the selected packet directions");
    require(!ValidateP2193PlayerControlNotification(64, "\4\0"sv, runtime) &&
                !ValidateP2193PlayerControlNotification(75, creditsStart, runtime + 1) &&
                !ValidateP2193PlayerControlNotification(139, "\6"sv, runtime),
            "unknown events or mismatched notification recipients are invalid");
}

} // namespace magicstar::tests
