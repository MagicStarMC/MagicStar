#include "MagicStar/PacketAdapters/P1001/P1001Ingress.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975PacketRoutes.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace packet_adapters;
using namespace std::string_view_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkRoutes() {
    using Route = P975ClientRoute;
    for (const auto id : {78U, 90U, 132U}) {
        for (const auto protocol : {944, 975}) {
            require(ClassifyP975ClientPacket(protocol, id) == Route::SpawnedWorld &&
                    ClassifyP975ClientPacket(protocol, id | 0x400U) == Route::Discard &&
                    ClassifyP975ClientPacket(protocol, id | 0x1000U) == Route::Discard,
                    "world editor needs a spawned primary player");
        }
        require(ClassifyP975ClientPacket(id) == Route::Discard, "editor escaped to the shared routes");
        for (const auto protocol : kP121SupportedProtocols)
            require(ClassifyP121ClientPacket(protocol, id) == (protocol == 685 ? Route::SpawnedWorld : Route::Discard),
                    "unexpected 1.21 editor");
        for (const auto protocol : {924, 945, 1001, 2225})
            require(ClassifyP975ClientPacket(protocol, id) == Route::Discard, "editor on another protocol");
    }
    for (const auto protocol : {924, 944, 975})
        require(ClassifyP975ClientPacket(protocol, 8) == Route::Bootstrap &&
                ClassifyP975ClientPacket(protocol, 77) == Route::World &&
                ClassifyP975ClientPacket(protocol, 133) == Route::Discard, "unrelated legacy route changed");
}

void checkPreserved(std::uint32_t id, std::string_view body) {
    std::string header;
    wire::appendVarUInt32(header, id);
    const auto valid = [&](std::string_view input, std::uint64_t runtime) {
        return ValidateP1001GameplayRequest(id, header + std::string(input), input, runtime);
    };
    require(valid(body, 42) && !valid(body, 0), "world editor needs a bound player");
    for (std::size_t end = 0; end < body.size(); ++end)
        require(!valid(body.substr(0, end), 42), "truncated world edit accepted");
    require(!valid(std::string(body) + '\0', 42), "trailing world edit bytes accepted");
}

void checkStructure(const std::string& body, const std::string& expected) {
    std::string output;
    require(ConvertP1001RequestBody(90, body, output) && output == expected &&
            ValidateP2168PlayerRequest(90, output, 42), "structure name presence or save mode changed");
    const auto rejected = [&](std::string_view input) {
        require(!ConvertP1001RequestBody(90, input, output) && output == expected,
                "invalid structure update accepted or changed the prior result");
    };
    for (std::size_t end = 0; end < body.size(); ++end)
        rejected(std::string_view(body).substr(0, end));
    rejected(body + '\0');
    auto invalid = body;
    invalid.back() = 2;
    rejected(invalid);
    for (const auto mode : {1, 4}) { // ZigZag -1 and 2.
        invalid = body;
        invalid[invalid.size() - 3] = static_cast<char>(mode);
        rejected(invalid);
    }
}


void checkP685Requests() {
    using namespace std::string_literals;
    using Route = P975ClientRoute;
    for (auto id : {24U, 78U, 90U, 92U, 120U, 132U, 155U, 156U, 171U, 194U})
        require(ClassifyP121ClientPacket(685, id) == Route::SpawnedWorld &&
                ClassifyP121ClientPacket(685, id | 1024) == Route::Discard &&
                ClassifyP121ClientPacket(686, id) == (id == 156 ? Route::SpawnedWorld : Route::Discard),
                "only the diagnostic report is shared with 686");
    for (auto id : {18, 20, 32, 37, 39, 40, 41, 53, 55, 57, 94, 173, 190, 305})
        require(ClassifyP121ClientPacket(685, id) == Route::Discard, "685 authority or deprecated request");
    const auto check = [](auto convert, unsigned id, const std::string& body, const std::string& expected) {
        std::string out;
        if (!convert(id, body, out) || out != expected)
            throw std::runtime_error("wrong 685 request " + std::to_string(id));
        for (std::size_t i = 0; i < body.size(); ++i)
            require(!convert(id, std::string_view(body).substr(0, i), out) && out == expected,
                    "685 truncated request");
        require(!convert(id, body + '\0', out) && out == expected, "685 trailing request");
    };
    const auto pos = "\2\xff\xff\xff\xff\x0f\4"s;
    const auto xyz = "\2\1\4"s;
    const auto fields = "\2\1\0\1x\0\1y"s;
    const auto tail = "\1\2\0\0\0\1"s;
    check(ConvertP685EditorRequest, 78, '\1' + pos + fields + tail, '\1' + xyz + fields + '\0' + tail);
    check(ConvertP685EditorRequest, 78, "\0\1\0\0\0"s + tail, "\0\1\0\0\0\0"s + tail);
    const auto end = std::string(28, '\0');
    const auto settings = "\0\1\0\0\0\5\0"s + pos + end;
    const auto modern = "\0\1\0\0\0\12\0"s + xyz + end;
    check(ConvertP685EditorRequest, 90, pos + "\1a\0\1\0\2"s + settings + "\2\1\0"s,
          xyz + "\1a\0\0\1\0\2"s + modern + "\1\1\0"s);
    check(ConvertP685EditorRequest, 132, "\1x"s + pos + settings + '\3', "\1x"s + xyz + modern + '\3');
    const auto sound = "\2"s + std::string(12, '\0') + '\1';
    const auto player = "\20minecraft:player"s;
    const auto target = "\x7b\4step"s + sound.substr(1) + player + std::string(11, '\0');
    check(ConvertP685SoundRequest, 24, sound + "\xfe\4\0\0"s, target);
    check(ConvertP685SoundRequest, 120, sound + player + "\0\0"s, target);
    require(ReadP685Violation("\0\2\x82\1\1x"s) == 65 && !ReadP685Violation("\0\6\0\0"s) &&
            !ReadP685Violation("\0\0\x80\x10\0"s), "685 violation diagnostic");
    checkPreserved(92, "\1\2xy"sv);
    checkPreserved(155, "\2\1x"sv);
    require(P685RequestNamesPlayer(155, "\2\1x"sv, 1) && !P685RequestNamesPlayer(155, "\2\1x"sv, 2) &&
            P685RequestNamesPlayer(171, "\1\0\0\0\0\0\0\0\1x\0"sv, 1) &&
            !P685RequestNamesPlayer(171, "\1\0\0\0\0\0\0\0\1x\0"sv, 2) &&
            !P685RequestNamesPlayer(171, {}, 0) && !P685RequestNamesPlayer(155, "\2"sv, std::nullopt),
            "685 debug or photo actor not bound");
    checkPreserved(171, "\1\0\0\0\0\0\0\0\1x\0"sv);
    checkPreserved(194, "\2\2\0\0\0\0\0\2\1x"sv);
}

} // namespace

void runP975WorldEditRequestsTests() {
    checkP685Requests();
    checkRoutes();
    // Identical Marshal bodies from gophertunnel v1.55.0, v1.56.0 and
    // v1.56.3-0.20260616182816-6353c49baf32. Block position (-129, -65, 513).
    constexpr auto command = "\x01\x81\x02\x81\x01\x82\x08\x02\x00\x01\x09say probe\x06output"
                             "\x08ORIGINAL\x04SAFE\x01\xb2\x9e\x43\xff\x01"sv;
    checkPreserved(78, command);
    checkPreserved(78, "\x00\xef\x9b\xaf\xcd\xf8\xac\xd1\x91\x81\x01\x09say probe"
                       "\x00\x04" "cart\x00\x00\x2a\x00\x00\x00\x00"sv);
    auto badCommand = std::string(command);
    badCommand[7] = 3;
    require(!ValidateP2168PlayerRequest(78, badCommand, 42), "unknown command block mode");
    badCommand = command;
    badCommand[0] = 2;
    require(!ValidateP2168PlayerRequest(78, badCommand, 42), "invalid command target flag");

    const std::string settings(
        "\x07" "default\x01\x00\x01\x0a\x2a\x86\x01\x81\x02\x81\x01\x82\x08\x95\x93\xd8\x9f\xee"
        "\x47\x02\x03\x02\x00\x00\xa0\x3f\x00\x00\x40\x3f\xb4\x53\x72\x91\x00\x00\xa0\xbf"
        "\x00\x00\x00\x3f\x00\x00\x40\x40"sv);
    const std::string position("\x81\x02\x81\x01\x82\x08"sv);
    const auto named = position + "\x05probe";
    const auto fields = "\x04SAFE\x04" "data\x01\x01\x06" + settings;
    const auto legacy = named + fields + std::string("\2\1\0"sv);
    const auto projected = named + '\1' + fields + std::string("\1\1\0"sv);
    checkStructure(legacy, projected);
    std::string output;
    require(!ValidateP2168PlayerRequest(90, legacy, 42) && !ConvertP1001RequestBody(90, projected, output),
            "nonempty filtered names require the correct wire layout");
    const auto empty = position + "\x05" "empty";
    const auto emptyFields = std::string("\0\0\0\1\4"sv) + settings + std::string("\0\0\1"sv);
    checkStructure(empty + emptyFields, empty + '\1' + emptyFields);

    auto request = "\x0eprobe:template" + position + settings + '\3';
    checkPreserved(132, request);
    request.back() = 4;
    require(!ValidateP2168PlayerRequest(132, request, 42), "unknown template operation");
    request.back() = 3;
    request.replace(request.size() - 5, 4, "\x00\x00\x80\x7f", 4);
    require(!ValidateP2168PlayerRequest(132, request, 42), "infinite structure pivot");
}

} // namespace magicstar::tests
