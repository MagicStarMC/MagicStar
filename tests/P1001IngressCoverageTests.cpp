#include "MagicStar/PacketAdapters/P1001/P1001Ingress.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace packet_adapters;
using namespace std::string_view_literals;
using Route = P1001IngressRoute;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string frameFor(std::uint32_t id, std::string_view body) {
    std::string frame;
    wire::appendVarUInt32(frame, id);
    frame.append(body);
    return frame;
}

void checkBootstrap() {
    constexpr auto radius = "\x10\x0c"sv;
    auto radiusFrame = frameFor(69, radius);
    require(ClassifyP1001Ingress(69) == Route::Bootstrap &&
                ValidateP1001BootstrapRequest(69, radiusFrame, radius), "radius before StartGame");
    const auto packBody = "\x03" "abc\x01\0\0\0"sv;
    require(ClassifyP1001Ingress(84) == Route::Bootstrap &&
                ValidateP1001BootstrapRequest(84, frameFor(84, packBody), packBody) &&
                !ValidateP1001BootstrapRequest(84, {}, "\x03" "abc\xff\xff\xff\xff"sv),
            "bounded pack control preserves nonnegative chunk index");

    constexpr auto announced = "\x0c"sv;
    require(ClassifyP1001Ingress(113) == Route::AnnouncedPlayer &&
                ValidateAnnouncedPlayerRequest(113, announced, 12) &&
                !ValidateAnnouncedPlayerRequest(113, announced, 0) &&
                !ValidateAnnouncedPlayerRequest(113, announced, 13),
            "local player initialization must match StartGame");
    constexpr auto dimensionEnd = "\x04\x01\x78\x56\x34\x12"sv;
    require(ValidateAnnouncedPlayerRequest(312, dimensionEnd, 12) &&
                !ValidateAnnouncedPlayerRequest(312, "\x04\x01\x78\x56\x34"sv, 12),
            "loading end preserves optional dimension screen ID");
}

void checkGameplay() {
    struct Case { std::uint32_t id; std::string_view body; };
    constexpr Case requests[] = {
        {9, "\0\x01\x01\x01" "a\x01" "x\0\0\0"sv},
        {27, "\x0c\x01\0\0"sv},
        {33, "\x06\0\0"sv},
        {36, "\x0c\0\0\0\0\0\0\0\0"sv},
        {47, "\x03\x01\0"sv},
        {56, "\0\0\0\x0a\0\0"sv},
        {101, "\x02\x01\x04null\0"sv},
        {332, "\1s\1p\0\1\1\0\0\0\0\1\0\0\0"sv},
        {177, "\x04test\x03" "a\0b"sv},
        {190, "\x01\x04test\x03" "a\0b"sv},
        {194, "\x04\x02\x03\x01\x01\0\x02\x02\x04test"sv},
        {306, "\0\0\0\0\0\0\0\0\0\0\0\0\x08\x01"sv},
    };
    for (const auto& [id, body] : requests) {
        require(ClassifyP1001Ingress(id) == Route::Gameplay &&
                    ValidateP1001GameplayRequest(id, frameFor(id, body), body, 12), "shared gameplay frame");
        require(!ValidateP1001GameplayRequest(id, frameFor(id, body), body, 0), "missing player binding");
        const auto trailing = std::string(body) + '\0';
        require(!ValidateP1001GameplayRequest(id, frameFor(id, trailing), trailing, 12), "trailing gameplay bytes");
        for (std::size_t length = 0; length < body.size(); ++length) {
            const auto truncated = body.substr(0, length);
            require(!ValidateP1001GameplayRequest(id, frameFor(id, truncated), truncated, 12), "truncated gameplay");
        }
    }
    require(!ValidateP1001GameplayRequest(27, {}, "\x0c\x02\0\0"sv, 12) &&
                !ValidateP1001GameplayRequest(36, {}, requests[3].body, 13) &&
                !ValidateP1001GameplayRequest(47, {}, "\x03\x25\0"sv, 12) &&
                !ValidateP1001GameplayRequest(190, {}, "\x02\x01x\0"sv, 12),
            "reject foreign or server actor state, new container types, and malformed optionals");
}

void checkUnrouted() {
    require(ClassifyP1001Ingress(1) == Route::RejectHandshake &&
                ClassifyP1001Ingress(193) == Route::RejectHandshake &&
                ClassifyP1001Ingress(8) == Route::ResourceResponse &&
                ClassifyP1001Ingress(129) == Route::ChunkControl &&
                ClassifyP1001Ingress(175) == Route::ChunkControl,
            "keep specialized login and terrain controls");
    for (const auto id : {74U, 93U})
        require(ClassifyP1001Ingress(id) == Route::BoundPlayer &&
                ClassifyP1001Ingress(id | 0x400U) == Route::Discard, "require bound primary player");
    for (const auto id : {90U, 315U, 343U})
        require(ClassifyP1001Ingress(id) == Route::BodyConversion, "versioned player request");
    std::string projected;
    require(ConvertP1001RequestBody(343, "\1\7\0\0\0\2"sv, projected) &&
            projected == "\7\0\0\0\16clientcanceled"sv &&
            !ConvertP1001RequestBody(343, "\0\2"sv, projected), "screen close needs a real form ID");
    constexpr auto named = "\x78\x56\x34\x12\10userbusy"sv;
    require(ConvertP1001RequestBody(343, named, projected) && projected == named &&
            !ConvertP1001RequestBody(343, "\x78\x56\x34\x12\10UserBusy"sv, projected) && projected == named,
            "a named close reason must match the native reason set");
    require(ConvertP1001RequestBody(315, std::string(40, 0), projected) && projected == std::string(41, 0),
            "diagnostics adds the optional system categories bit");
    auto edit = std::string(50, 0);
    edit[47] = 2;
    require(ConvertP1001RequestBody(90, edit, projected) && projected.size() == 51 &&
            projected[4] == 1 && projected[48] == 1, "structure filtered name and redstone mode");
    const auto prior = projected;
    std::string fullEdit(3, '\0');
    constexpr auto nameBytes = 1024U * 1024U - 52;
    wire::appendVarUInt32(fullEdit, nameBytes);
    fullEdit.append(nameBytes, 'x');
    fullEdit.append(edit.substr(4));
    require(fullEdit.size() == 1024U * 1024U && !ConvertP1001RequestBody(90, fullEdit, projected) &&
            projected == prior, "adding a filtered-name presence byte must not overflow the target budget");
    auto sample = std::string(37, '\0') + '\1' + std::string("\1a\1b"sv) + std::string(9, '\0') +
                  '\1' + std::string("\1s"sv) + std::string(18, '\0');
    auto expected = sample;
    expected.insert(51, 2, '\0');
    expected.insert(expected.size() - 1, 1, '\0');
    require(ConvertP1001RequestBody(315, sample, projected) && projected == expected,
            "diagnostic defaults go after each entity and the system records, before whisker scopes");
    for (std::size_t end = 0; end < sample.size(); ++end)
        require(!ConvertP1001RequestBody(315, std::string_view(sample).substr(0, end), projected) &&
                projected == expected, "a partial diagnostics frame cannot overwrite an accepted conversion");
    require(!ConvertP1001RequestBody(343, "\1\7\0\0\0\5"sv, projected) &&
            !ConvertP1001RequestBody(343, "\1\7\0\0\0\0\0"sv, projected) && projected == expected,
            "a close must contain exactly a known reason and one form ID");
    for (const auto id : {18U, 32U, 39U, 46U, 94U, 777U}) {
        require(ClassifyP1001Ingress(id) == Route::Discard, "unverified requests cannot fall through");
    }
    for (unsigned id = 353; id <= 360; ++id) {
        require(ClassifyP1001Ingress(id) == Route::Discard, "2225-only family does not route from 1001");
    }
    for (const auto id : {4U, 8U, 27U, 31U, 47U, 113U, 144U, 194U, 354U}) {
        require(ClassifyP1001Ingress(id | 0x400U) == Route::Discard &&
                    ClassifyP1001Ingress(id | 0x1000U) == Route::Discard, "only the primary-to-primary route exists");
    }
    require(P1001InputNamesPlayer(31, "\x0c"sv, 12) && !P1001InputNamesPlayer(31, "\x0d"sv, 12) &&
                P1001InputNamesPlayer(44, "\x01\x0c"sv, 12) &&
                !P1001InputNamesPlayer(44, "\x01"sv, 12), "equipment and animation bind the actual player");
    const auto report = std::string(18, '\x80') + '\x08' + std::string(50, '\0');
    auto newerReport = report;
    newerReport[18] = '\x10';
    require(ClassifyP1001Ingress(322) == Route::Gameplay &&
                ValidateP1001GameplayRequest(322, {}, report, 12) &&
                !ValidateP1001GameplayRequest(322, {}, newerReport, 12) &&
                !ValidateP1001GameplayRequest(322, {}, std::string_view(report).substr(0, report.size() - 1), 12),
            "1001 prediction sync preserves the 130-bit range and shared 12-float body");
}

} // namespace

void runP1001IngressCoverageTests() {
    checkBootstrap();
    checkGameplay();
    checkUnrouted();
}

} // namespace magicstar::tests
