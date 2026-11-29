#include "MagicStar/PacketAdapters/P2193/P2193DebugPresentation.h"

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace std::string_literals;
using namespace std::string_view_literals;
using packet_adapters::ValidateP2193DebugPresentationNotification;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void requireCompleteNotification(std::uint32_t id, std::string_view body) {
    require(ValidateP2193DebugPresentationNotification(id, body), "valid debug presentation notification");
    for (std::size_t size = 0; size < body.size(); ++size) {
        require(!ValidateP2193DebugPresentationNotification(id, body.substr(0, size)), "truncated notification");
    }
    require(!ValidateP2193DebugPresentationNotification(id, std::string(body) + '\0'), "notification trailing bytes");
}

} // namespace

void runP2193DebugPresentationTests() {
    using namespace packet_adapters;
    for (std::uint32_t id = 0; id <= 0x3ffU; ++id) {
        require(IsP2193DebugPresentationNotification(id) == (id == 164 || id == 331),
                "only debug markers and graphics overrides use this policy");
    }

    // Both native readers agree on the action strings, optional marker, and packed ARGB.
    constexpr auto clear = "\x11" "cleardebugmarkers\0"sv;
    constexpr auto marker = "\x12" "adddebugmarkercube\1\6\xe5\x9d\x90\xe6\xa0\x87"
                            "\0\0\xb5\xc2\0\0\x16\x43\0\x40\x52\x43\x80\x30\xa0\xff"
                            "\0\0\0\0\0\0\1\0"sv;
    requireCompleteNotification(164, clear);
    requireCompleteNotification(164, marker);
    requireCompleteNotification(164, "\7invalid\0"sv);
    require(!ValidateP2193DebugPresentationNotification(164, "\1\0\0\0"sv), "legacy numeric marker action");
    require(!ValidateP2193DebugPresentationNotification(164, "\7unknown\0"sv), "unknown marker action");
    require(!ValidateP2193DebugPresentationNotification(164, "\x12" "adddebugmarkercube\0"sv), "missing marker");
    auto invalid_presence = std::string(marker);
    invalid_presence[19] = '\2';
    require(!ValidateP2193DebugPresentationNotification(164, invalid_presence), "invalid marker presence");

    auto markerText = [](std::uint32_t size) {
        auto body = "\x12" "adddebugmarkercube\1"s;
        wire::appendVarUInt32(body, size);
        body.append(size, 'x');
        body.append(24, '\0');
        return body;
    };
    require(ValidateP2193DebugPresentationNotification(164, markerText(4096)), "maximum marker text length");
    require(!ValidateP2193DebugPresentationNotification(164, markerText(4097)), "oversize marker text");

    for (unsigned parameter = 0; parameter <= 51; ++parameter) {
        auto body = std::string(5, '\0');
        body.push_back(static_cast<char>(parameter));
        body.push_back(static_cast<char>(parameter % 2));
        requireCompleteNotification(331, body);
    }
    requireCompleteNotification(331,
        "\2\0\0\0\0\xcd\xcc\xcc\x3d\xcd\xcc\x4c\x3e\x9a\x99\x99\x3e"
        "\0\0\x40\x3f\x66\x66\x66\x3f\xcd\xcc\xcc\x3e\0\0\0\x3f\1\x33\x33\x13\x40\0"
        "\x10" "minecraft:plains\1\x0e" "example:viewer\x16\0"sv);
    requireCompleteNotification(331,
        "\0\0\1\xcd\xcc\xcc\x3d\0\0\x80\x3e\0\0\x40\x3f"
        "\x10" "minecraft:plains\1\x0e" "example:viewer\2\0"sv);
    require(!ValidateP2193DebugPresentationNotification(331, "\0\0\0\0\0\x34\0"sv), "unknown graphics parameter");
    require(!ValidateP2193DebugPresentationNotification(331, "\0\0\0\0\0\0\2"sv), "invalid graphics reset flag");

    auto graphicsStrings = [](std::uint32_t biome_size, std::uint32_t player_size) {
        auto body = std::string(3, '\0');
        wire::appendVarUInt32(body, biome_size);
        body.append(biome_size, 'b');
        body.push_back('\1');
        wire::appendVarUInt32(body, player_size);
        body.append(player_size, 'p');
        body.append(2, '\0');
        return body;
    };
    require(ValidateP2193DebugPresentationNotification(331, graphicsStrings(255, 255)), "maximum identifier lengths");
    require(!ValidateP2193DebugPresentationNotification(331, graphicsStrings(256, 255)), "oversize biome identifier");
    require(!ValidateP2193DebugPresentationNotification(331, graphicsStrings(255, 256)), "oversize player identifier");

    auto excessive_keyframes = "\x80\2"s;
    excessive_keyframes.append(256 * 16 + 6, '\0');
    require(!ValidateP2193DebugPresentationNotification(331, excessive_keyframes), "oversize keyframe list");
}

} // namespace magicstar::tests
