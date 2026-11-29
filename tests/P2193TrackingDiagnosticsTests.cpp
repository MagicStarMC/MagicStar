#include "MagicStar/PacketAdapters/P2168/P2168PlayerRequests.h"
#include "MagicStar/PacketAdapters/P2168/P2168PositionTracking.h"
#include "MagicStar/PacketAdapters/P2193/P2193TrackingDiagnostics.h"

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace std::string_view_literals;
using namespace std::string_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string fromHex(std::string_view hex) {
    const auto digit = [](char value) {
        return value <= '9' ? value - '0' : value - 'a' + 10;
    };
    std::string bytes;
    for (std::size_t index = 0; index < hex.size(); index += 2) {
        bytes.push_back(static_cast<char>(digit(hex[index]) * 16 + digit(hex[index + 1])));
    }
    return bytes;
}

} // namespace

void runP2193TrackingDiagnosticsTests() {
    using namespace packet_adapters;

    // gophertunnel v1.62.0 and v1.63.0 independently encode the same typed reports.
    const auto report2193 = fromHex(
        "00806f420000000000000000000000000000000000000000000000000000000000006040"
        "023a08070605040302016d0100000000000000"
        "02067a6f6d626965106d696e6563726166743a7a6f6d626965080706050403020132"
        "0000803f000010c000008c42106d696e6563726166743a6e6574686572"
        "00000000000000000000ff00000000000000000000000000"
        "01047469636b7500000000000000080706050403020113"
        "0105776f726c647500000000000000"
        "0104726f6f74022020070000000000000005000000000000000200000000000000");
    const auto report2225 = fromHex(
        "00806f420000000000000000000000000000000000000000000000000000000000006040"
        "023a08070605040302016d0100000000000000"
        "02067a6f6d626965106d696e6563726166743a7a6f6d626965080706050403020132"
        "010000803f000010c000008c4201106d696e6563726166743a6e6574686572"
        "00000000000000000000ff010000000000000000000000000100"
        "01047469636b7500000000000000080706050403020113"
        "010105776f726c647500000000000000"
        "0104726f6f74022020070000000000000005000000000000000200000000000000");

    std::string converted;
    require(ConvertP2193DiagnosticsToP2225(report2193, converted) && converted == report2225,
            "required entity fields and categories must become present optionals");
    for (std::size_t length = 0; length < report2193.size(); ++length) {
        require(!ConvertP2193DiagnosticsToP2225(std::string_view(report2193).substr(0, length), converted) &&
                    converted == report2225,
                "a short diagnostics report must leave the output intact");
    }
    require(!ConvertP2193DiagnosticsToP2225(report2193 + '\0', converted) && converted == report2225,
            "diagnostics must consume the entire source body");
    auto unknownCategory = report2193;
    unknownCategory[37] = '\x6e';
    require(!ConvertP2193DiagnosticsToP2225(unknownCategory, converted) && converted == report2225,
            "2225 Executable memory category must be rejected in 2193");

    auto empty = std::string(41, '\0');
    auto expectedEmpty = std::string(39, '\0') + "\1\0\0"s;
    require(ConvertP2193DiagnosticsToP2225(empty, empty) && empty == expectedEmpty,
            "the empty required categories list must stay present when conversion aliases the source");
    auto overlongCount = std::string(36, '\0') + "\x80\0\0\0\0\0"s;
    require(!ConvertP2193DiagnosticsToP2225(overlongCount, converted),
            "a noncanonical list count must be rejected");

    constexpr std::uint32_t bodyBudget = 1024 * 1024;
    constexpr std::uint32_t labelBytes = bodyBudget - 1 - 36 - 5 - 3 - 1 - 24;
    const auto scopeReport = [](std::uint32_t labelSize) {
        std::string report(36, '\0');
        report.append("\0\0\0\0\1"sv);
        wire::appendVarUInt32(report, labelSize);
        report.append(labelSize, 'a');
        report.append(1 + 24, '\0');
        return report;
    };
    require(ConvertP2193DiagnosticsToP2225(scopeReport(labelBytes), converted) && converted.size() == bodyBudget &&
                !ConvertP2193DiagnosticsToP2225(scopeReport(labelBytes + 1), converted),
            "the diagnostics limit must account for bytes inserted by conversion");

    require(ValidateP2193Disconnect("\xaa\x02\1"sv) &&
                ValidateP2193Disconnect("\xa8\x02\0\3" "a\0b\0"sv) &&
                !ValidateP2193Disconnect("\xac\x02\1"sv) &&
                !ValidateP2193Disconnect("\1\1"sv) &&
                !ValidateP2193Disconnect("\0\2"sv) &&
                !ValidateP2193Disconnect("\0\0\0"sv) &&
                !ValidateP2193Disconnect("\0\1\0"sv),
            "disconnect reasons and the two native message variants must be bounded");

    constexpr auto coordinates = "\1\0\0\0\0\x80\x3f\0\0\0\xc0\0\0\x20\x41"sv;
    constexpr auto hidden = "\xfe\xff\xff\xff\xff\xff\xff\xff\xff\1\1\2"sv;
    require(ValidateP2193PlayerLocation(coordinates) && ValidateP2193PlayerLocation(hidden) &&
                !ValidateP2193PlayerLocation(coordinates.substr(0, coordinates.size() - 1)) &&
                !ValidateP2193PlayerLocation("\1\1\0"sv) &&
                !ValidateP2193PlayerLocation("\1\0\2"sv) &&
                !ValidateP2193PlayerLocation("\1\2\4"sv) &&
                !ValidateP2193PlayerLocation(std::string(hidden) + '\0'),
            "player location must have matching outer and inner discriminators");

    constexpr auto trackingQuery = "\0\xff\xff\xff\xff\x0f"sv;
    constexpr auto trackingBroadcast = "\2\xff\xff\xff\xff\x0f\x0a\0\0"sv;
    require(ValidateP2168PlayerRequest(154, trackingQuery, 42) &&
                !ValidateP2168PlayerRequest(154, "\1\0"sv, 42) &&
                !ValidateP2168PlayerRequest(154, trackingQuery.substr(0, trackingQuery.size() - 1), 42) &&
                ValidateP2168PositionTrackingBroadcast(trackingBroadcast) &&
                !ValidateP2168PositionTrackingBroadcast("\3\0\x0a\0\0"sv) &&
                !ValidateP2168PositionTrackingBroadcast(std::string(trackingBroadcast) + '\0'),
            "the shared tracking grammar must preserve independent signed database IDs and complete NBT");

    std::string receipts;
    wire::appendVarUInt32(receipts, 10000);
    receipts.append(10000, '\0');
    require(ValidateP2168PlayerServiceRequest(92, receipts) &&
                !ValidateP2168PlayerServiceRequest(92, std::string_view(receipts).substr(1)) &&
                !ValidateP2168PlayerServiceRequest(92, "\x91\x4e"sv) &&
                ValidateP2168PlayerServiceRequest(155, "\1\3" "a\0b"sv) &&
                !ValidateP2168PlayerServiceRequest(155, "\1\3" "a\0"sv),
            "the shared service readers must retain receipt order and opaque debug bytes");
}

} // namespace magicstar::tests
