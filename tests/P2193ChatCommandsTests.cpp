#include "MagicStar/PacketAdapters/P2193/P2193ChatCommands.h"
#include "MagicStar/PacketAdapters/P2168/P2168AvailableCommands.h"
#include "MagicStar/PacketAdapters/P944/P944AvailableCommands.h"
#include "MagicStar/PacketAdapters/P975/P975Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975NativeBootstrap.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace std::string_view_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

} // namespace

void runChatCommands2193Tests() {
    using namespace packet_adapters;

    constexpr auto chat = "\0\1\1\4Alex\2hi\0\0\1\2h*"sv;
    constexpr auto translated = "\1\2\2\3key\1\4Alex\0\0\0"sv;
    require(IsP2193ChatCommandRequest(9) && IsP2193ChatCommandNotification(9),
            "Text should be registered in both directions");
    require(ValidateP2193ChatCommandRequest(9, chat) &&
                !ValidateP2193ChatCommandRequest(9, translated),
            "only authored Chat should be admitted from players");
    require(!ValidateP2193ChatCommandRequest(9, chat.substr(0, chat.size() - 1)),
            "truncated filtered chat should be discarded");

    const auto request = std::string("\5/time\6player"sv) + std::string(16, '\x3c')
                         + std::string("\3req\xed\xff\xff\xff\xff\xff\xff\xff\0\6latest"sv);
    require(IsP2193ChatCommandRequest(77) && !IsP2193ChatCommandNotification(77) &&
                ValidateP2193ChatCommandRequest(77, request),
            "player command origin should preserve fixed-width actor, request and version fields");
    auto nonplayer = request;
    nonplayer.replace(7, 6, "entity");
    require(!ValidateP2193ChatCommandRequest(77, nonplayer),
            "player request cannot enter as a different origin");
    auto wrongVersion = request;
    wrongVersion.replace(wrongVersion.size() - 6, 6, "custom");
    require(!ValidateP2193ChatCommandRequest(77, wrongVersion),
            "unknown semantic version should be discarded");
    auto explicitVersion = request;
    explicitVersion.replace(explicitVersion.size() - 7, 7, "\x0d" "updateaquatic"sv);
    require(ValidateP975PlayerRequest(77, explicitVersion, 12) &&
                !ValidateP975PlayerRequest(77, nonplayer, 12) &&
                !ValidateP975PlayerRequest(77, wrongVersion, 12),
            "early legacy command requests admit known versions with player origin only");

    std::string output;
    for (const auto body : {chat, translated}) {
        require(ConvertP2225ChatCommandNotificationToP2193(9, body, output) && output == body,
                "authored and parameterized Text should preserve the server bytes");
    }
    const auto previous = output;
    require(!ConvertP2225ChatCommandNotificationToP2193(9, "\1\0\2\3key\0\0\0"sv, output)
                && output == previous,
            "mismatched text type and category should not change output");

    const auto origin = std::string("\6player"sv) + std::string(16, '\x3c')
                        + std::string("\3req\xed\xff\xff\xff\xff\xff\xff\xff"sv);
    const auto reply = origin + std::string("\7dataset\1\0\0\0\1\2ok\1\1\4Alex\1\2{}"sv);
    require(IsP2193ChatCommandNotification(79) && !IsP2193ChatCommandRequest(79) &&
                ConvertP2225ChatCommandNotificationToP2193(79, reply, output) && output == reply,
            "command output should preserve origin, messages and optional dataset");
    require(ValidateP975NativeGameplayBody(79, reply) &&
                !ValidateP975NativeGameplayBody(79, std::string_view(reply).substr(0, reply.size() - 1)),
            "early legacy command output preserves full player results only");
    require(!ConvertP2225ChatCommandNotificationToP2193(
                79, std::string_view(reply).substr(0, reply.size() - 1), output) && output == reply,
            "a truncated command output must fail atomically");

    auto catalog = std::string("\0\0\0\0\0\1\1c\0\0\0\3any\xff\xff\xff\xff"
                               "\0\1\0\1\1p\x5a\0\x10\0\0\0\0\0"sv);
    require(IsP2193ChatCommandNotification(76) && !IsP2193ChatCommandRequest(76) &&
                ConvertP2225ChatCommandNotificationToP2193(76, catalog, output) && output == catalog,
            "native hard slash-command symbol 90 must retain its p2193 value");
    auto unsupported = catalog;
    unsupported[25] = '\x5f';
    require(ConvertP2225ChatCommandNotificationToP2193(76, unsupported, output) &&
                output == std::string(8, '\0'),
            "a future hard symbol removes only its overload and the now-empty command");
    auto mixed = catalog;
    mixed[20] = '\2';
    mixed.insert(mixed.size() - 2, std::string("\0\1\1p\x5f\0\x10\0\0\0"sv));
    require(ConvertP2225ChatCommandNotificationToP2193(76, mixed, output) && output == catalog,
            "an unsupported overload must not hide the rest of the command");
    auto expected2168 = catalog;
    expected2168[25] = '\x58';
    require(ConvertP2225AvailableCommandsToP2168(mixed, output) == AvailableCommandsConversionStatus::Converted &&
                output == expected2168, "2168 filters overloads and still remaps the surviving hard symbol");
    const auto chained = "\0\1\1v\0\0\1\1c\1\0\x57\0\0\0"sv;
    require(ConvertP2225AvailableCommandsToP975(chained, output) == P975AvailableCommandsConversionStatus::Converted &&
                output == chained &&
                ConvertP2225AvailableCommandsToP944(chained, output) == P975AvailableCommandsConversionStatus::Converted &&
                output == chained && ConvertP2225ChatCommandNotificationToP2193(76, chained, output) &&
                output == chained, "chained argument type is independent of the value table size");
    auto badChain = std::string(chained);
    badChain[10] = '\1';
    require(ConvertP2225AvailableCommandsToP975(badChain, output) == P975AvailableCommandsConversionStatus::InvalidBody &&
                output == chained, "out-of-range chained value indexes are still rejected");

    const auto update = "\4soft\2\1a\1b\2"sv;
    require(IsP2193ChatCommandNotification(114) && !IsP2193ChatCommandRequest(114) &&
                ConvertP2225ChatCommandNotificationToP2193(114, update, output) && output == update,
            "soft enum update should retain name, option order and action");
    require(!ConvertP2225ChatCommandNotificationToP2193(114, "\4soft\0\3"sv, output)
                && output == update,
            "unknown soft-enum update action must fail atomically");
}

} // namespace magicstar::tests
