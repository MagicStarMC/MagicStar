#include "MagicStar/PacketAdapters/Common/LegacyDisplayNotices.h"

#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {

void runLegacyDisplayNoticesTests() {
    using namespace packet_adapters;
    using namespace std::string_literals;
    using namespace std::string_view_literals;
    const std::array<float, 3> position{-1.5f, 64, 0.5f};
    const auto coordinates = "\0\0\xc0\xbf\0\0\x80\x42\0\0\0\x3f"s;
    const auto reject = [](int protocol, unsigned id, std::string_view body) {
        std::string output = "sentinel";
        if (ProjectLegacyDisplayNotice(protocol, id, body, output) || output != "sentinel")
            throw std::runtime_error("unexpected display notice " + std::to_string(protocol) + "/" + std::to_string(id));
    };
    const auto check = [&](int protocol, unsigned id, std::string_view body, std::string_view expected) {
        std::string output = "sentinel";
        if (!ProjectLegacyDisplayNotice(protocol, id, body, output) || output != expected)
            throw std::runtime_error("display notice mismatch " + std::to_string(protocol) + "/" + std::to_string(id));
        for (std::size_t end = 0; end < body.size(); ++end) reject(protocol, id, body.substr(0, end));
        reject(protocol, id, std::string(body) + '\0');
    };
    const auto form = "\xac\2\2{}"sv;
    const auto objective = "\7sidebar\3obj\5Title\5dummy\2"sv;
    const auto timings = "\1\x80\1\0\2" "42\1x"s;
    const auto title = "\4\3raw"s + timings;
    const auto filtered = title + "\4safe"s;
    const auto verify = [&](int protocol) {
        check(protocol, 87, "\3pop\0\0"sv, protocol < 712 ? "\3pop\0"sv : "\3pop\0\0"sv);
        check(protocol, 87, "\0\1\1"sv, protocol < 712 ? "\0\1"sv : "\0\1\1"sv);
        if (protocol < 712) reject(protocol, 87, "\0\0\1"sv);
        else check(protocol, 87, "\0\0\1"sv, "\0\0\1"sv);
        check(protocol, 88, filtered, protocol < 712 ? "\4\4safe"s + timings : filtered);
        check(protocol, 88, title + '\0', protocol < 712 ? title : title + '\0');
        check(protocol, 88, "\20\0\0\0\0\0\0\0"sv, protocol < 712 ? "\20\0\0\0\0\0\0"sv : "\20\0\0\0\0\0\0\0"sv);
        check(protocol, 100, form, form);
        check(protocol, 103, form, form);
        check(protocol, 104, "\2" "42"sv, "\2" "42"sv);
        check(protocol, 106, "\3obj"sv, "\3obj"sv);
        check(protocol, 107, objective, objective);
        check(protocol, 107, "\4list\0\0\0\0"sv, "\4list\0\0\0\0"sv);
        check(protocol, 107, "\11belowname\3obj\0\0\0"sv, "\11belowname\3obj\0\0\0"sv);
        for (const auto effect : {"\1\0\0\0"sv, "\x1c\0\0\0"sv, "\x1d\0\0\0"sv, "\x24\0\0\0"sv})
            check(protocol, 130, effect, effect);
        if (protocol < 898) reject(protocol, 130, "\x25\0\0\0"sv);
        else check(protocol, 130, "\x25\0\0\0"sv, "\x25\0\0\0"sv);
        reject(protocol, 130, "\0\0\0\0"sv);
        reject(protocol, 130, "\x26\0\0\0"sv);
        reject(protocol, 130, "\0\0\0\x1d"sv);
        reject(protocol, 130, "\x1d\0\0\x80"sv);
        check(protocol, 176, "\4test\x80\1"sv, "\4test\x80\1"sv);
        check(protocol, 179, "\1"sv, "\1"sv);
        check(protocol, 186, "\2Hi\3msg"sv, "\2Hi\3msg"sv);
        std::string locks = "sentinel";
        if (protocol < 944) {
            reject(protocol, 196, "\6"sv);
            for (auto mask : {"\0"sv, "\2"sv, "\4"sv, "\6"sv}) {
                if (!ProjectPositionedInputLocks(protocol, mask, position, locks) ||
                    locks != std::string(mask) + coordinates ||
                    !ProjectPositionedInputLocks(protocol, mask, {0, 0, 0}, locks) ||
                    locks != std::string(mask) + std::string(12, '\0'))
                    throw std::runtime_error("wrong recipient input lock position");
            }
            if (!ProjectPositionedInputLocks(protocol, "\4"sv, position, locks) || locks != '\4' + coordinates ||
                !ProjectPositionedInputLocks(protocol, "\x40"sv, position, locks) || locks != '\0' + coordinates ||
                !ProjectPositionedInputLocks(protocol, "\xf2\x3f"sv, position, locks) || locks != '\2' + coordinates)
                throw std::runtime_error("stale movement lock after switching to a narrower restriction");
        } else {
            if (ProjectPositionedInputLocks(protocol, "\6"sv, position, locks) || locks != "sentinel")
                throw std::runtime_error("modern lock acquired a legacy position");
            check(protocol, 196, "\0"sv, "\0"sv);
            check(protocol, 196, "\6"sv, "\6"sv);
            check(protocol, 196, "\x40"sv, protocol == 944 ? "\0"sv : "\x40"sv);
            check(protocol, 196, "\xf6\x3f"sv, protocol == 944 ? "\6"sv : "\xf6\x3f"sv);
            reject(protocol, 196, "\x80\x40"sv);
        }
        if (protocol == 685) reject(protocol, 310, ""sv);
        else check(protocol, 310, ""sv, ""sv);
        reject(protocol, 101, form);
        reject(protocol, 102, ""sv);
    };
    for (int protocol : kP121SupportedProtocols) verify(protocol);
    for (int protocol : {924, 944, 975}) verify(protocol);
    for (int protocol : {0, 684, 687, 820, 899, 1001, 2225}) {
        reject(protocol, 100, form);
        reject(protocol, 130, "\x1d\0\0\0"sv);
    }
    std::string untouched = "sentinel";
    for (auto body : {""sv, "\1"sv, "\10"sv, "\x80\x40"sv, "\0\0"sv, "\x86\0"sv, "\x80"sv})
        if (ProjectPositionedInputLocks(924, body, position, untouched) || untouched != "sentinel")
            throw std::runtime_error("unsupported input lock mask published");
    for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                      -30000002.0f, 30000002.0f})
        if (ProjectPositionedInputLocks(685, "\2"sv, {1, 2, bad}, untouched) || untouched != "sentinel")
            throw std::runtime_error("invalid lock position published");
    reject(975, 87, "\3pop\2\0"sv);
    reject(975, 87, "\3pop\0\2"sv);
    reject(975, 87, "\0\0\0"sv);
    reject(975, 88, "\1\0\0\0\0\0\0\0"sv);
    reject(685, 88, "\22\0\0\0\0\0\0\0"sv);
    reject(685, 88, title + "\x80\0"s);
    reject(975, 100, "\x80\0\2{}"sv);
    reject(975, 103, "\0\0"sv);
    reject(975, 103, "\0\xff\xff\xff\xff\x10"sv);
    reject(975, 104, "\2" "9x"sv);
    reject(975, 104, "\24" "18446744073709551616"sv);
    reject(975, 106, "\0"sv);
    reject(975, 107, "\3bad\0\0\0\0"sv);
    reject(975, 107, "\4list\0\0\0\1"sv);
    reject(975, 107, "\4list\0\0\0\4"sv);
    reject(975, 176, "\0\0"sv);
    reject(975, 176, "\4test\1"sv);
    reject(975, 179, "\2"sv);
    reject(975, 186, "\x80\0\0"sv);
    reject(975, 196, "\1"sv);
    reject(975, 196, "\10"sv);
    reject(975, 196, "\x80\x40"sv);
    reject(975, 196, "\x80\0"sv);
    reject(924, 196, std::string(13, '\0'));
    reject(975, 108, "\0"sv);
    // Keep the wire lengths valid on both sides of the budget.
    std::string output;
    const auto padded = std::string(1024 * 1024 - 6, ' ') + "{}";
    const auto largeForm = "\0\xfc\xff\x3f"s + padded;
    if (!ProjectLegacyDisplayNotice(975, 100, largeForm, output) || output != largeForm)
        throw std::runtime_error("form at body limit rejected");
    reject(975, 100, "\0\xfd\xff\x3f "s + padded);
    const auto sound = std::string(65536 - 5, 'x') + "\0\0"s;
    const auto largeStop = "\xfb\xff\3"s + sound;
    if (!ProjectLegacyDisplayNotice(975, 87, largeStop, output) || output != largeStop)
        throw std::runtime_error("stop sound at body limit rejected");
    reject(975, 87, "\xfc\xff\3x"s + sound);
}

} // namespace magicstar::tests
