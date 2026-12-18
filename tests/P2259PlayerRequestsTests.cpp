#include "MagicStar/PacketAdapters/P2259/P2259Routes.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {
using namespace magicstar::packet_adapters;
using namespace std::string_view_literals;
using p2259::Ingress;

void expect(PacketId id, std::string_view body, Ingress expected) {
    std::string output = "keep";
    if (p2259::BootstrapRequest(id) || p2259::ProjectRequest(id, body, output) != expected ||
        output != "keep") {
        throw std::runtime_error("Unexpected 2259 route or output for packet " + std::to_string(id) +
                                 ", bytes " + std::to_string(body.size()));
    }
}

void checkFrame(PacketId id, std::string_view body) {
    expect(id, body, Ingress::Original);
    for (std::size_t n = 0; n < body.size(); ++n)
        expect(id, body.substr(0, n), Ingress::Discard);
    expect(id, std::string(body) + '\0', Ingress::Discard);
}

std::string script(std::size_t channelSize, std::size_t payloadSize) {
    std::string body;
    wire::appendVarUInt32(body, static_cast<std::uint32_t>(channelSize));
    body.append(channelSize, 'a');
    wire::appendVarUInt32(body, static_cast<std::uint32_t>(payloadSize));
    body.append(payloadSize, '\xff');
    return body;
}
} // namespace

void runP2259PlayerRequestsTests() {
    checkFrame(48, "\4\0\1"sv);
    checkFrame(48, "\x80\x01\xff\0"sv);
    expect(48, "\4\0\2"sv, Ingress::Discard);
    expect(48, "\x80\0\0\1"sv, Ingress::Discard);
    expect(48, "\xff\xff\xff\xff\x10\0\1"sv, Ingress::Discard);

    for (unsigned value = 0; value <= 255; ++value) {
        const std::string byte(1, static_cast<char>(value));
        const auto checkEnum = [&](PacketId id, std::string_view body, bool valid) {
            if (valid) checkFrame(id, body);
            else expect(id, body, Ingress::Discard);
        };
        checkEnum(60, byte, value <= 3);
        checkEnum(64, byte + '\0', value >= 1 && value <= 3);
        checkEnum(139, byte, value == 0 || value == 2 || value == 4);
        for (const auto id : {62, 105})
            checkEnum(id, byte, value == 0 || value == 2 || value == 4 || value == 10 || value == 12);
    }
    for (const auto id : {60, 62, 105, 139}) {
        expect(id, "\x80\0"sv, Ingress::Discard);
        expect(id, "\x80\1"sv, Ingress::Discard);
        expect(id, "\xff\xff\xff\xff\x10"sv, Ingress::Discard);
    }
    expect(64, "\1\1"sv, Ingress::Discard);

    std::string boss("\x82\1\1\3abc\0\0\0\x80\x3f\7\4"sv);
    for (unsigned action = 0; action <= 9; ++action) {
        boss[2] = static_cast<char>(action);
        if (action == 1 || action == 3 || action == 8) checkFrame(74, boss);
        else expect(74, boss, Ingress::Discard);
    }
    boss[2] = 1;
    boss.back() = 5;
    expect(74, boss, Ingress::Discard);
    boss.back() = 0;
    boss[boss.size() - 2] = 8;
    expect(74, boss, Ingress::Discard);
    expect(74, "\2\0\1\0\0\0\0\0\0\0\0"sv, Ingress::Discard);

    checkFrame(177, "\3mod\3\0\xff\1"sv);
    checkFrame(177, script(256, 0));
    expect(177, script(0, 1), Ingress::Discard);
    expect(177, script(257, 1), Ingress::Discard);
    expect(177, "\x81\0x\0"sv, Ingress::Discard);
    expect(177, "\1x\x80\0"sv, Ingress::Discard);
    expect(177, script(1, 1024 * 1024 - 5), Ingress::Original);
    expect(177, script(1, 1024 * 1024 - 4), Ingress::Discard);
    for (const auto id : {155, 190, 194, 1023}) expect(id, "\0\1x\0"sv, Ingress::Discard);
}
} // namespace magicstar::tests
