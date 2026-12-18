#include "MagicStar/PacketAdapters/Common/LegacyPlayerNotices.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {

void runLegacyPlayerNoticesTests() {
    using namespace std::string_literals;
    using namespace std::string_view_literals;
    using namespace packet_adapters;
    const auto reject = [](int protocol, unsigned id, std::string_view body, std::uint64_t recipient = 300) {
        std::string output = "sentinel";
        if (ProjectLegacyPlayerNotice(protocol, id, body, output, recipient) || output != "sentinel")
            throw std::runtime_error("unexpected legacy publication " + std::to_string(protocol) + "/" + std::to_string(id));
    };
    const auto check = [&](int protocol, unsigned id, std::string_view body, std::string_view expected) {
        std::string output = "sentinel";
        if (!ProjectLegacyPlayerNotice(protocol, id, body, output, 300) || output != expected)
            throw std::runtime_error("legacy notice mismatch " + std::to_string(protocol) + "/" + std::to_string(id));
        for (std::size_t end = 0; end < body.size(); ++end) reject(protocol, id, body.substr(0, end));
        reject(protocol, id, std::string(body) + '\0');
    };
    const auto position = "\0\0\x80\x3f\0\0\x80\xbf\0\0\0\0"s;
    const auto maxVar64 = std::string(9, '\xff') + '\1';
    // Native AddPainting samples use (-4.5, 123.75, -0.0), signed unique IDs and unsigned runtime IDs.
    const auto paintingPosition = "\0\0\x90\xc0\0\x80\xf7\x42\0\0\0\x80"s;
    const auto painting = "\2\2"s + paintingPosition;
    const auto aztec = "\x49\x26"s + paintingPosition + "\2\5Aztec"s;
    const auto donkeyKong = "\xfe"s + std::string(8, '\xff') + '\1' + maxVar64 + paintingPosition + "\4\12DonkeyKong"s;
    const auto pointer = maxVar64 + "\x81\1"s + paintingPosition + "\6\7Pointer"s;
    const auto cleanup = "\4\x3f\1\x78\x56\x34\x12\0\0\x3f\1\0\0\0\0\x3f\1\x78\x56\x34\x12"sv;
    const auto boost = maxVar64 + "\0\xff\xff\xff\xff\x0f"s + maxVar64;
    const auto particle = "\2\1"s + position + "\4test"s;
    const auto cube = "\22adddebugmarkercube"s;
    const auto marker = "\1x"s + position;
    const auto duration = "\7\0\0\0\0\0\0\0"s;
    const auto rgba = "\0\0\x80\x3f\0\0\0\0\0\0\0\0\0\0\x80\x3f"s;
    const auto boss = "\x81\1\0\3raw\4safe\0\0\x80\x3f\7\4"s;
    const auto location = "\x81\1\0\0"s + position;
    const auto property = "\x81\1\x80\1\2\16setintoverride\xff\xff\xff\xff"s;
    const auto pieces = "\x81\x80\1\3"s + std::string(16, 'a') + std::string(16, 'b') + std::string(16, 'a');
    const auto verify = [&](int protocol) {
        check(protocol, 22, painting + "\0\5Kebab"s, painting + "\0\5Kebab"s);
        check(protocol, 22, aztec, aztec);
        check(protocol, 22, donkeyKong, donkeyKong);
        check(protocol, 22, pointer, pointer);
        reject(protocol, 22, painting + "\1\5Kebab"s);
        reject(protocol, 22, "\xea\1\xa1\1"s + paintingPosition + "\10\14BurningSkull"s);
        check(protocol, 38, "\1\2\x80\1"sv, "\1\2\x80\2"sv);
        check(protocol, 38, "\0\0\0"sv, "\0\0\0"sv);
        for (char action : {0, 1, 2, 3}) {
            const std::string event{action, '\0'};
            check(protocol, 64, event, event);
        }
        reject(protocol, 64, "\4\0"sv);
        reject(protocol, 64, "\0\1"sv);
        for (char action : {0, 2, 4}) {
            const std::string settings(1, action);
            check(protocol, 139, settings, settings);
        }
        reject(protocol, 139, "\1"sv);
        reject(protocol, 139, "\6"sv);
        reject(protocol, 139, "\x80\0"sv);
        check(protocol, 152, "\xac\2\0"sv, "\xac\2\0"sv);
        check(protocol, 152, pieces, pieces);
        reject(protocol, 152, "\0\0"sv);
        reject(protocol, 152, "\x81\0\0"sv);
        reject(protocol, 152, "\1\x80\0"sv);
        reject(protocol, 152, "\1\xff\xff\xff\xff\x0f"sv);
        reject(protocol, 152, "\1\2"s + std::string(16, 'a'));
        check(protocol, 75, "\xac\2\0"sv, "\xac\2\0"sv);
        check(protocol, 75, "\xac\2\2"sv, "\xac\2\2"sv);
        if (protocol < 786) reject(protocol, 308, "\1\2\2"sv);
        else {
            check(protocol, 308, "\3\0\24\30\2"sv, "\3\0\24\30\2"sv);
            check(protocol, 308, "\0\0"sv, "\0\0"sv);
            reject(protocol, 308, "\1\32\2"sv);
            reject(protocol, 308, "\1\1\0"sv);
            reject(protocol, 308, "\1\0\4"sv);
            reject(protocol, 308, "\x41"s + std::string(66, '\0'));
        }
        if (protocol < 729) {
            reject(protocol, 317, "\0"sv);
            reject(protocol, 317, cleanup);
        } else {
            check(protocol, 317, "\0"sv, "\0"sv);
            check(protocol, 317, cleanup, cleanup);
            const auto lastName = static_cast<char>(protocol < 944 ? 63 : 66);
            const auto lastContainer = "\1"s + lastName + "\1\xff\xff\xff\xff"s;
            check(protocol, 317, lastContainer, lastContainer);
            reject(protocol, 317, "\3\0\0"s + static_cast<char>(lastName + 1) + "\0\0\0"s);
        }
        if (protocol < 748) reject(protocol, 318, boost);
        else {
            check(protocol, 318, boost, boost);
            check(protocol, 318, "\1\0\xfe\xff\xff\xff\x0f\0"sv, "\1\0\xfe\xff\xff\xff\x0f\0"sv);
            check(protocol, 318, "\x80\1\0\x80\1\1"sv, "\x80\1\0\x80\1\1"sv);
            for (char effect : {1, 2, 4}) reject(protocol, 318, "\1"s + effect + "\0\0"s);
        }
        check(protocol, 118, particle + '\0', particle + '\0');
        check(protocol, 118, particle + "\1\2{}"s, particle + "\1\2{}"s);
        check(protocol, 74, boss, protocol < 776 ? "\x81\1\0\4safe\0\0\x80\x3f\0\0\6\4"sv
                                               : "\x81\1\0\3raw\4safe\0\0\x80\x3f\0\0\6\4"sv);
        check(protocol, 74, "\1\5\3raw\0\0\0\0\0\0\0"sv, protocol < 776 ? "\1\5\3raw"sv : "\1\5\3raw\0"sv);
        check(protocol, 74, "\1\2\0\0\0\0\0\0\0\0"sv, "\1\2"sv);
        check(protocol, 164, "\21cleardebugmarkers\0"sv, protocol < 898 ? "\1\0\0\0"sv : "\21cleardebugmarkers"sv);
        check(protocol, 164, cube + '\1' + marker + "\0\0\xff\xff"s + duration,
              (protocol < 898 ? "\2\0\0\0"s : cube) + marker + rgba + duration);
        if (protocol < 859) reject(protocol, 325, property);
        else {
            check(protocol, 325, property, "\x81\1\x80\1\2\xff\xff\xff\xff"sv);
            check(protocol, 325, "\1\0\0\16clearoverrides"sv, "\1\0\0"sv);
            check(protocol, 325, "\1\0\1\16removeoverride"sv, "\1\0\1"sv);
            check(protocol, 325, "\1\0\3\20setfloatoverride\0\0\x80\xbf"sv, "\1\0\3\0\0\x80\xbf"sv);
        }
        if (protocol < 800) reject(protocol, 326, location);
        else {
            check(protocol, 326, location, "\0\0\0\0\x81\1"s + position);
            check(protocol, 326, "\x81\1\1\2"sv, "\1\0\0\0\x81\1"sv);
        }
    };
    for (int protocol : kP121SupportedProtocols) verify(protocol);
    for (int protocol : {924, 944, 975}) verify(protocol);
    for (int protocol : {0, 820, 899, 1001, 2225}) {
        reject(protocol, 22, pointer);
        reject(protocol, 38, "\0\0\1"sv);
        reject(protocol, 64, "\1\0"sv);
        reject(protocol, 139, "\2"sv);
        reject(protocol, 152, pieces);
        reject(protocol, 317, cleanup);
        reject(protocol, 318, boost);
    }
    reject(975, 22, "\0\1"s + position + "\0\5Kebab"s);
    reject(975, 22, "\1\0"s + position + "\0\5Kebab"s);
    reject(975, 22, "\x82\0\2"s + position + "\0\5Kebab"s);
    reject(975, 22, "\2"s + std::string(9, '\xff') + '\2' + position + "\0\5Kebab"s);
    reject(975, 22, painting + "\0\0"s);
    reject(975, 22, painting + "\0\3a\0b"s);
    const auto longestMotif = painting + "\0\x80\2"s + std::string(256, 'x');
    check(975, 22, longestMotif, longestMotif);
    reject(975, 22, painting + "\0\x81\2"s + std::string(257, 'x'));
    reject(975, 317, "\1\0\2"sv);
    reject(975, 317, "\x80\0"sv);
    reject(975, 317, "\xff\xff\xff\xff\x0f"sv);
    reject(975, 318, "\0\0\0\0"sv);
    reject(975, 318, "\1\0\xff\xff\xff\xff\x10\0"sv);
    reject(975, 318, "\1\0\0"s + std::string(9, '\xff') + '\2');
    reject(975, 318, "\1\0\0\x80\0"sv);
    reject(975, 324, property);
    std::string highest = "\0\0"s;
    binary::appendVarUInt(highest, UINT64_MAX >> 1);
    check(975, 38, highest, "\0\0\xfe"s + std::string(8, '\xff') + '\1');
    std::string overflow = "\0\0"s;
    binary::appendVarUInt(overflow, std::uint64_t{1} << 63);
    reject(975, 38, overflow);
    reject(944, 38, "\0\0\x80\0"sv);
    reject(944, 75, "\xac\2\0"sv, 301);
    reject(944, 75, "\0\0"sv, 0);
    reject(944, 75, "\xac\2\4"sv);
    reject(944, 118, particle + '\2');
    reject(944, 118, "\3\1"s + position + "\1x\0"s);
    reject(944, 118, "\2\1"s + position + "\0\0"s);
    reject(944, 118, std::string(kP975GameplayBodyBudget + 1, '\0'));
    reject(944, 164, cube + '\0');
    reject(944, 164, "\21cleardebugmarkers\1"sv);
    reject(944, 325, "\1\0\1\16clearoverrides"sv);
    reject(944, 325, "\1\0\4\0"sv);
    reject(944, 326, "\1\1\0"sv);
    reject(944, 326, "\1\2\4"sv);
    const auto infinity = "\0\0\x80\x7f"s;
    const auto badPosition = infinity + std::string(8, '\0');
    for (std::size_t offset : {0, 4, 8})
        reject(944, 22, "\1\1"s + std::string(position).replace(offset, 4, infinity) + "\0\5Kebab"s);
    reject(944, 118, "\1\1"s + badPosition + "\1x\0"s);
    reject(944, 164, cube + "\1\0"s + badPosition + std::string(12, '\0'));
    reject(944, 325, "\1\0\3\20setfloatoverride"s + infinity);
    reject(944, 326, "\1\0\0"s + badPosition);
    for (char action : {1, 3, 8, 9}) reject(944, 74, "\1"s + action + std::string(8, '\0'));
    for (char colour : {0, 6, 8}) reject(944, 74, boss.substr(0, boss.size() - 2) + colour + '\0');
    reject(944, 74, "\1\5\x81\2"s + std::string(257 + 7, '\0'));
}

} // namespace magicstar::tests
