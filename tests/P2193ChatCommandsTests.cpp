#include "MagicStar/PacketAdapters/P2193/P2193ChatCommands.h"
#include "MagicStar/PacketAdapters/P2168/P2168AvailableCommands.h"
#include "MagicStar/PacketAdapters/P944/P944AvailableCommands.h"
#include "MagicStar/PacketAdapters/P975/P975Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975NativeBootstrap.h"
#include "MagicStar/Runtime/P2193CommandCatalog.h"

#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

namespace magicstar::tests {
namespace {

using namespace std::string_view_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkSelfSignedChatIdentity() {
    using namespace packet_adapters;
    using namespace std::string_literals;
    constexpr auto local = "10935940238181169406"sv;
    const auto field = [](std::string_view text) {
        std::string bytes;
        wire::appendVarUInt32(bytes, static_cast<std::uint32_t>(text.size()));
        bytes.append(text);
        return bytes;
    };
    const auto original = "\x09\0\1\1"s + field("ChatLab");
    const auto suffix = field("platform") + '\1' + field("filtered");
    for (auto msg : {"123"s, "1"s, std::string(130, 'x'), "hello \xe4\xbd\xa0"s}) {
        const auto prefix = original + field(msg);
        const auto missing = prefix + '\0' + suffix;
        const auto expected = prefix + field(local) + suffix;
        auto frame = missing;
        FillMissingOfflineChatXuid(frame, "ChatLab", local);
        require(frame == expected && ValidateP2168PlayerChat(std::string_view(frame).substr(1)),
                "insert only the selected XUID and retain author, text, platform and filtered message");
        FillMissingOfflineChatXuid(frame, "ChatLab", local);
        require(frame == expected, "an already complete packet stays exact");
    }
    const auto plain = original + field("123") + "\0\0\0"s;
    auto withoutFilter = plain;
    FillMissingOfflineChatXuid(withoutFilter, "ChatLab", local);
    require(withoutFilter == original + field("123") + field(local) + "\0\0"s, "no filtered message");
    const auto unchanged = [&](std::string frame) {
        const auto before = frame;
        FillMissingOfflineChatXuid(frame, "ChatLab", local);
        return frame == before;
    };
    for (std::size_t i = 0; i < plain.size(); ++i)
        require(unchanged(plain.substr(0, i)), "truncation is never repaired");
    require(unchanged(original + field("123") + field("13579") + suffix) &&
            unchanged("\x09\0\1\1"s + field("Different") + field("123") + "\0\0\0"s) &&
            unchanged("\x89\x08"s + plain.substr(1)) && unchanged("\x4d"s + plain.substr(1)) &&
            unchanged("\x09\0\1\7"s + plain.substr(4)) && unchanged(plain + '\0') &&
            unchanged(original + field("") + "\0\0\0"s) &&
            unchanged(original + field("1") + "\x80\0\0\0"s) &&
            unchanged(original + field("1") + "\0\0\2"s),
            "do not mask explicit claims or reinterpret other origins, non-chat frames or invalid data");
    auto unverified = plain;
    FillMissingOfflineChatXuid(unverified, "ChatLab", "");
    FillMissingOfflineChatXuid(unverified, "ChatLab", "invalid");
    require(unverified == plain, "no projection without the verified account");
}

void checkCommandPublication() {
    P2193CommandCatalog catalog;
    P2193CommandCatalog replacementPeer;
    require(catalog.select().expired(), "updates require a catalog");
    auto skipped = catalog.replace();
    require(catalog.select().expired() && !catalog.publish(skipped),
            "a prepared catalog alone cannot authorize updates");
    require(catalog.beginSend(skipped), "begin a native write");
    auto nestedUpdate = catalog.select();
    require(catalog.matches(nestedUpdate), "synchronous enum update may use the current writer");
    bool isolated = false;
    std::thread reader([&] {
        isolated = catalog.select().expired() && !catalog.publish(skipped);
    });
    reader.join();
    require(isolated && !replacementPeer.publish(skipped), "isolate writers and replacement peers");
    skipped.reset();
    require(nestedUpdate.expired() && catalog.select().expired(),
            "an unsubmitted write cannot authorize later updates");

    auto outer = catalog.replace();
    require(catalog.beginSend(outer), "retry after cancellation");
    auto oldUpdate = catalog.select();
    auto inner = catalog.replace();
    require(!catalog.matches(oldUpdate) && !catalog.beginSend(outer) &&
            catalog.beginSend(inner) && catalog.publish(inner) && !catalog.publish(outer),
            "a nested catalog must supersede the outer writer");
    auto committed = catalog.select();
    inner.reset();
    std::thread observer([&] {
        isolated = catalog.matches(committed) && !catalog.matches(oldUpdate);
    });
    observer.join();
    require(isolated, "a completed catalog admits other writers on this generation");
    auto malformed = catalog.replace();
    malformed.reset();
    require(!catalog.matches(committed) && catalog.select().expired(),
            "a rejected replacement closes updates even when the old catalog was valid");
}

} // namespace

void runChatCommands2193Tests() {
    checkSelfSignedChatIdentity();
    checkCommandPublication();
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

    // Go 2225 and 2193 both encode permission 1 by name. Through 860 the
    // permission is one byte, while the dynamic enum and its update stay intact.
    constexpr auto prefix = "\0\0\0\0\0\1\4test\11test desc\0\0"sv;
    constexpr auto tail = "\xff\xff\xff\xff\0\1\0\1\13destination\0\0\20\4\0\0"
                          "\1\5place\3\6nether\3end\11overworld\0"sv;
    const auto dynamic = std::string(prefix) + "\15gamedirectors" + std::string(tail);
    const auto early = std::string(prefix) + "\1" + std::string(tail);
    require(ConvertP2225ChatCommandNotificationToP2193(76, dynamic, output) && output == dynamic,
            "preserve a catalog naming its dynamic parameter and permission");
    for (int protocol : {685, 860, 898}) {
        require(ConvertP2225AvailableCommandsToP121(protocol, dynamic, output) ==
                    P975AvailableCommandsConversionStatus::Converted &&
                output == (protocol == 898 ? dynamic : early),
                "the permission layout boundary must not change dynamic argument references");
    }
    constexpr auto remove = "\5place\2\6nether\3end\1"sv;
    require(ConvertP2225ChatCommandNotificationToP2193(114, remove, output) &&
            output == remove && ValidateP975NativeGameplayBody(114, remove),
            "the same enum name and removal order must survive on both layouts");
}

} // namespace magicstar::tests
