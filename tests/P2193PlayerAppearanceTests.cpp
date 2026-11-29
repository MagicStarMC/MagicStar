#include "MagicStar/PacketAdapters/P2193/P2193PlayerAppearance.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace std::string_view_literals;
using packet_adapters::InspectP2193BossEvent;
using packet_adapters::P2193BossEventKind;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

} // namespace

void runP2193PlayerAppearanceTests() {
    using Kind = P2193BossEventKind;
    constexpr auto nativeBody = "\x4a\0\0\0\0\0\0\0\0\0"sv;
    for (std::uint8_t action = 0; action <= 8; ++action) {
        std::string body(nativeBody);
        body[1] = static_cast<char>(action);
        const auto expected = action == 1 || action == 3 || action == 8
            ? Kind::Request : Kind::Notification;
        require(InspectP2193BossEvent(body) == expected,
                "2193 BossEvent must distinguish native requests from notifications");
        for (std::size_t end = 0; end < body.size(); ++end) {
            require(InspectP2193BossEvent(std::string_view(body).substr(0, end)) == Kind::Malformed,
                    "truncated BossEvent must be rejected");
        }
        require(InspectP2193BossEvent(body + '\0') == Kind::Malformed,
                "BossEvent must consume its entire body");
    }

    constexpr auto wideBoss = "\xff\xff\xff\xff\xff\xff\xff\xff\xff\x01\x01\x06"
                              "\xe5\x87\x8b\xe7\x81\xb5\x04" "Boss\0\0\x60\x3f\x07\x04"sv;
    require(InspectP2193BossEvent(wideBoss) == Kind::Request,
            "a signed 64-bit boss ID and both names must survive inspection");

    auto extraPlayer = std::string(nativeBody);
    extraPlayer[1] = '\1';
    extraPlayer.insert(1, "\xf2\xc0\x01");
    require(InspectP2193BossEvent(extraPlayer) == Kind::Malformed,
            "the 2168 player ID slot must not be read from a 2193 request");

    auto invalidFields = std::string(nativeBody);
    invalidFields[1] = '\x09';
    require(InspectP2193BossEvent(invalidFields) == Kind::Malformed, "unknown BossEvent action");
    invalidFields[1] = '\x01';
    invalidFields[8] = '\x08';
    require(InspectP2193BossEvent(invalidFields) == Kind::Malformed, "unknown BossEvent color");
    invalidFields[8] = '\0';
    invalidFields[9] = '\x05';
    require(InspectP2193BossEvent(invalidFields) == Kind::Malformed, "unknown BossEvent overlay");

    std::string title("\x4a\x05\x80\x02", 4);
    title.append(256, 'n');
    title.append(7, '\0');
    require(InspectP2193BossEvent(title) == Kind::Notification, "native title limit is 256 bytes");
    title[2] = static_cast<char>(0x81);
    title.insert(4, 1, 'n');
    require(InspectP2193BossEvent(title) == Kind::Malformed, "title beyond the native limit");
}

} // namespace magicstar::tests
