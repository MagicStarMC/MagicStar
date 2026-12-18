#include "MagicStar/PacketAdapters/Common/LegacyPlayControls.h"
#include "MagicStar/PacketAdapters/P1001/P1001Ingress.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/PacketAdapters/P2193/P2193PlayerAppearance.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {

void runLegacyPlayControlTests() {
    using namespace packet_adapters;
    using namespace std::string_literals;
    using namespace std::string_view_literals;
    const auto require = [](bool condition, const char* message) {
        if (!condition) throw std::runtime_error(message);
    };
    for (const auto id : {60U, 62U, 64U, 74U, 75U, 98U, 105U, 109U, 139U, 177U, 178U}) {
        require(ClassifyP975ClientPacket(id) == P975ClientRoute::World && !IsP944OnlyPacket(id),
                "legacy control must require a world session");
        for (int protocol : kP121SupportedProtocols)
            require(ClassifyP121ClientPacket(protocol, id) == P975ClientRoute::World &&
                    ClassifyP121ClientPacket(protocol, id | 1024) == P975ClientRoute::Discard,
                    "missing 1.21 control or accepted a subclient");
        for (int protocol : {924, 944, 975})
            require(ClassifyP975ClientPacket(protocol, id) == P975ClientRoute::World &&
                    ClassifyP975ClientPacket(protocol, id | 4096) == P975ClientRoute::Discard,
                    "legacy control requires the authenticated primary world player");
    }
    const auto valid = [](unsigned id, std::string_view body, std::uint64_t runtime = 300) {
        std::string frame;
        wire::appendVarUInt32(frame, id);
        frame.append(body);
        return ValidateP1001GameplayRequest(id, frame, body, runtime);
    };
    const auto check = [&](unsigned id, std::string_view body) {
        require(valid(id, body) && !valid(id, body, 0), "legacy player control binding");
        for (std::size_t end = 0; end < body.size(); ++end)
            require(!valid(id, body.substr(0, end)), "truncated legacy control");
        require(!valid(id, std::string(body) + '\0'), "trailing legacy control bytes");
    };
    for (char difficulty : {0, 1, 2, 3}) check(60, std::string(1, difficulty));
    require(!valid(60, "\4"sv) && !valid(60, "\x80\0"sv), "invalid difficulty");
    for (unsigned id : {62U, 105U}) {
        for (char gameType : {0, 2, 4, 10, 12}) check(id, std::string(1, gameType));
        require(!valid(id, "\1"sv) && !valid(id, "\6"sv) && !valid(id, "\10"sv) &&
                !valid(id, "\16"sv) && !valid(id, "\x82\0"sv), "invalid or obsolete game type");
    }
    for (char type : {1, 2, 3}) check(64, std::string{type, '\0'});
    require(!valid(64, "\0\0"sv) && !valid(64, "\4\0"sv) && !valid(64, "\1\1"sv), "simple event subtype");
    check(75, "\xac\2\2"sv);
    require(!valid(75, "\xac\2\2"sv, 301) && !valid(75, "\xac\2\0"sv) && !valid(75, "\xac\2\4"sv) &&
            !valid(75, "\xac\x82\0\2"sv), "credits must finish for this player only");
    check(98, "\x81\1\6\0\1\3npc"sv);
    require(!valid(98, "\x81\1\7\0\1\3npc"sv), "invalid NPC request");
    check(109, "\0\2\x7f\4\x0c"sv);
    require(!valid(109, "\1\2\x7f\4\0"sv) && !valid(109, "\0\2\x7f\4\x0d"sv), "lab action or reaction");
    for (char action : {0, 2, 4}) check(139, std::string(1, action));
    require(!valid(139, "\1"sv) && !valid(139, "\6"sv) && !valid(139, "\x80\0"sv), "multiplayer action");
    check(177, "\3abc\3\0\xff\1"sv);
    check(177, "\x80\2"s + std::string(256, 'x') + '\0');
    require(!valid(177, "\0\0"sv) && !valid(177, "\x81\2"s + std::string(257, 'x') + '\0') &&
            !valid(177, "\1x\x80\x80\x40"s + std::string(1024 * 1024, 'x')), "script message limits");
    check(178, "\3\2\5"sv);
    require(!valid(178, "\4\2\5"sv) && !valid(178, "\3\3\5"sv) && !valid(178, "\3\2\6"sv),
            "code builder enum bounds");

    const auto rejectBoss = [&](std::string_view body, std::optional<std::int64_t> player = -65) {
        std::string output = "unchanged";
        require(!ConvertLegacyBossRequestToP2225(body, player, output) && output == "unchanged",
                "invalid boss request accepted or changed output");
    };
    for (char action : {1, 3, 8}) {
        const auto prefix = "\xd8\4"s + action;
        const auto request = prefix + "\x81\1"s;
        std::string output;
        require(ConvertLegacyBossRequestToP2225(request, -65, output) && output == prefix + std::string(8, '\0') &&
                InspectP2193BossEvent(output) == P2193BossEventKind::Request, "boss request projection");
        for (std::size_t end = 0; end < request.size(); ++end) rejectBoss(std::string_view(request).substr(0, end));
        rejectBoss(request + '\0');
        rejectBoss(request, std::nullopt);
        rejectBoss(request, 300);
        rejectBoss(prefix + '\1', -1);
    }
    for (char action : {0, 2, 4, 5, 6, 7, 9}) rejectBoss("\2"s + action + "\x81\1"s);
    rejectBoss("\2\x81\2\x81\1"sv);
    rejectBoss("\2\1\x81\x81\0"sv);
    rejectBoss(std::string(10, '\xff') + "\1\x81\1"s);
}

} // namespace magicstar::tests
