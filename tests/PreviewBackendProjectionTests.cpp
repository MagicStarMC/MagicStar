#include "MagicStar/PacketAdapters/Preview/PreviewBackendProjection.h"

#include <array>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace packet_adapters;
using namespace packet_adapters::preview_backend;
using preview_wire::BodyDisposition;
using namespace std::string_literals;
using namespace std::string_view_literals;

constexpr auto C2S = PacketDirection::ClientToServer;
constexpr auto S2C = PacketDirection::ServerToClient;
constexpr ProtocolPair kToPreview{2225, 2259};
constexpr ProtocolPair kToFixed{2259, 2225};

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkNegotiationOwnership() {
    auto output = "keep"s;
    constexpr auto fixedRequest = "\0\0\x08\xb1"sv;
    constexpr auto previewRequest = "\0\0\x08\xd3"sv;
    const auto fixed = ProjectPacket({C2S, kToPreview, 193}, fixedRequest, output);
    const auto preview = ProjectPacket({C2S, kToFixed, 193}, previewRequest, output);
    require(fixed.route == PacketRoute::NativeNegotiation && fixed.body && *fixed.body && !fixed &&
                preview.route == PacketRoute::NativeNegotiation && preview.body && *preview.body && !preview &&
                output == "keep",
            "validate the negotiated source version without delivering replacement bytes");

    const auto wrongVersion = ProjectPacket({C2S, kToFixed, 193}, fixedRequest, output);
    require(wrongVersion.route == PacketRoute::NativeNegotiation && wrongVersion.body &&
                wrongVersion.body->disposition == BodyDisposition::InvalidBody && output == "keep",
            "native negotiation retains the source version check");

    const auto previewSettings = std::string(10, '\0') + '\2';
    const auto response = ProjectPacket({S2C, kToFixed, 143}, previewSettings, output);
    require(response.route == PacketRoute::NativeNegotiation && response.body && *response.body && !response &&
                output == "keep",
            "the native response retains its own SCTP recovery profile");
    const auto responseAsInput = ProjectPacket({C2S, kToFixed, 143}, previewSettings, output);
    require(responseAsInput.route == PacketRoute::UnsupportedDirection && !responseAsInput.body && output == "keep",
            "network settings have no client-to-server body projection");
}

void checkRouteCategories() {
    struct PacketCase {
        PacketId packet;
        PacketDirection direction;
        bool previewOnly;
    };
    constexpr std::array packetSet{
        PacketCase{166, S2C, false}, PacketCase{167, S2C, false},
        PacketCase{361, C2S, true}, PacketCase{361, S2C, true},
        PacketCase{362, C2S, true}, PacketCase{363, S2C, true},
        PacketCase{364, C2S, true}, PacketCase{365, S2C, true},
        PacketCase{366, S2C, true}, PacketCase{367, C2S, true}, PacketCase{367, S2C, true},
    };
    auto output = "keep"s;
    for (const auto entry : packetSet) {
        const auto forward = ProjectPacket({entry.direction, kToPreview, entry.packet}, {}, output);
        const auto reverse = ProjectPacket({entry.direction, kToFixed, entry.packet}, {}, output);
        require(forward.route == (entry.previewOnly ? PacketRoute::TargetOnlyPacket : PacketRoute::SourceOnlyPacket) &&
                    reverse.route == (entry.previewOnly ? PacketRoute::SourceOnlyPacket : PacketRoute::TargetOnlyPacket) &&
                    !forward.body && !reverse.body && output == "keep",
                "added and removed packets retain their source and target availability");
    }
    const auto unknown = ProjectPacket({S2C, kToPreview, 58}, {}, output);
    const auto wrongPair = ProjectPacket({S2C, {2225, 2225}, 5}, {}, output);
    const auto wrongDirection = ProjectPacket({C2S, kToPreview, 357}, {}, output);
    require(unknown.route == PacketRoute::OutsideModeledDelta && !unknown.body &&
                wrongPair.route == PacketRoute::UnsupportedProtocolPair && !wrongPair.body &&
                wrongDirection.route == PacketRoute::UnsupportedDirection && !wrongDirection.body &&
                output == "keep",
            "unknown, unsupported-pair and unsupported-direction cases preserve the output");
}

void checkModeledBodies() {
    auto output = "\x02\1"s;
    const auto shared = output;
    const auto accepted = ProjectPacket({S2C, kToPreview, 5}, output, output);
    require(accepted && output == shared, "byte identity is alias-safe through the backend entry point");

    const auto reason = ProjectPacket({S2C, kToFixed, 5}, "\xbe\x02\1"sv, output);
    const auto malformed = ProjectPacket({S2C, kToPreview, 5}, "\x02"sv, output);
    require(reason.route == PacketRoute::ModeledBody && reason.body &&
                reason.body->disposition == BodyDisposition::CannotRepresent &&
                malformed.route == PacketRoute::ModeledBody && malformed.body &&
                malformed.body->disposition == BodyDisposition::InvalidBody &&
                output == shared,
            "report modeled refusal and malformed body without publishing output");

    const auto fog = "\x11"s + std::string(17, '\0');
    const auto tooMany = ProjectPacket({S2C, kToPreview, 160}, fog, output);
    require(tooMany.route == PacketRoute::ModeledBody && tooMany.body &&
                tooMany.body->disposition == BodyDisposition::CapacityExceeded && output == shared,
            "carry the typed capacity result to the packet-level caller");
}

void checkTransferProjection(ProtocolId baseProtocol) {
    const ProtocolPair forward{baseProtocol, 2259};
    const ProtocolPair reverse{2259, baseProtocol};
    const auto base = "\3srv\xbc\x4a\1\0"s;
    auto output = base;
    require(ProjectPacket({S2C, forward, 85}, output, output) && output == base + '\0' &&
            ProjectPacket({S2C, reverse, 85}, output, output) && output == base,
            "Transfer adds/removes only the absent UI marker, including aliased bodies");

    const auto rejected = [&](ProtocolPair pair, const std::string& body, BodyDisposition why) {
        const auto projection = ProjectPacket({S2C, pair, 85}, body, output);
        return projection.route == PacketRoute::ModeledBody && projection.body &&
               projection.body->disposition == why && output == base;
    };
    const auto ui = base + '\1' + std::string(10, '\0');
    require(rejected(reverse, ui, BodyDisposition::CannotRepresent) &&
            rejected(reverse, ui.substr(0, ui.size() - 1), BodyDisposition::InvalidBody) &&
            rejected(reverse, base, BodyDisposition::InvalidBody) &&
            rejected(forward, base + '\0', BodyDisposition::InvalidBody),
            "fully validate Transfer framing before refusing a present UI");

    constexpr std::size_t budget = 1024 * 1024;
    // A three-byte string length and four fixed bytes leave no space for the target UI marker.
    const auto exact = "\xf9\xff\x3f"s + std::string(budget - 7, 'a') + "\xbc\x4a\1\0"s;
    require(rejected(forward, exact, BodyDisposition::CapacityExceeded) &&
            rejected(reverse, exact + '\0', BodyDisposition::CapacityExceeded),
            "count the complete source and target Transfer bodies against the budget");
    for (const auto order : {forward, reverse}) {
        const auto wrong = ProjectPacket({C2S, order, 85}, {}, output);
        require(wrong.route == PacketRoute::UnsupportedDirection && !wrong.body && output == base,
                "Transfer has no inbound projection in either protocol order");
    }
}

void checkThirdTransferBinding() {
    checkTransferProjection(2168);
    // Native-checked services fixture: gathering is present with all five optional fields absent.
    const auto gathering = "\x0f" "fixture.invalid\x38\x4a\0\1"s +
        "\x88\x77\x66\x55\x44\x33\x22\x11\x00\xff\xee\xdd\xcc\xbb\xaa\x99"s +
        "\x0a" "experience\0\0\x07" "creator\0\0\0"s;
    auto output = gathering;
    require(ProjectPacket({S2C, {2168, 2259}, 85}, output, output) && output == gathering + '\0' &&
            ProjectPacket({S2C, {2259, 2168}, 85}, output, output) && output == gathering,
            "direct third-version Transfer preserves the nested gathering bytes");
    for (const auto order : {ProtocolPair{2168, 2259}, ProtocolPair{2259, 2168}}) {
        for (PacketId id = 0; id < 1024; ++id) {
            if (id == 85) continue;
            for (auto direction : {C2S, S2C}) {
                require(ClassifyPacket({direction, order, id}) == PacketRoute::UnsupportedProtocolPair,
                        "the Transfer binding must not enable any other packet");
            }
        }
    }
    for (const auto order : {ProtocolPair{2168, 2225}, ProtocolPair{2225, 2168}, ProtocolPair{2259, 2259},
                             ProtocolPair{2193, 2259}, ProtocolPair{2259, 2193}}) {
        const auto refused = ProjectPacket({S2C, order, 85}, gathering, output);
        require(refused.route == PacketRoute::UnsupportedProtocolPair && !refused.body && output == gathering,
                "same-format and unbound Transfer pairs remain outside the rehearsal");
    }
}

void checkThirdSoundBinding() {
    constexpr ProtocolPair forward{2193, 2259};
    constexpr ProtocolPair reverse{2259, 2193};
    constexpr PacketId playSound = 86;
    // 2225 native writer control "play-sound-loop-2-handle-present".
    const auto base = "\x09" "note.harp" "\x22\x82\x01\x2d\0\0\x20\x3f\0\0\xb0\x3f"
                      "\4\0\1\x11\x32\x54\x76\x98\xba\xdc\xfe\0"s;
    const auto preview = base + "\0\0"s;
    auto output = base;
    require(ProjectPacket({S2C, forward, playSound}, output, output) && output == preview &&
            ProjectPacket({S2C, reverse, playSound}, output, output) && output == base,
            "direct PlaySound projection preserves native base bytes in both orders, even when aliased");

    const auto rejected = [&](ProtocolPair pair, std::string_view body, BodyDisposition why) {
        const auto projection = ProjectPacket({S2C, pair, playSound}, body, output);
        return projection.route == PacketRoute::ModeledBody && projection.body &&
               projection.body->disposition == why && output == base;
    };
    const auto delayed = base + "\1\0\0\x80\x3f\0"s;
    const auto attached = base + "\0\1\0"s;
    require(rejected(reverse, delayed, BodyDisposition::CannotRepresent) &&
            rejected(reverse, attached, BodyDisposition::CannotRepresent) &&
            rejected(reverse, delayed + '\0', BodyDisposition::InvalidBody) &&
            rejected(reverse, attached.substr(0, attached.size() - 1), BodyDisposition::InvalidBody) &&
            rejected(reverse, base, BodyDisposition::InvalidBody) &&
            rejected(forward, preview, BodyDisposition::InvalidBody),
            "validate PlaySound framing before refusing delay or attachment and preserve output on failure");

    for (const auto pair : {forward, reverse}) {
        const auto inbound = ProjectPacket({C2S, pair, playSound}, {}, output);
        require(inbound.route == PacketRoute::UnsupportedDirection && !inbound.body && output == base,
                "direct PlaySound has no client-to-server projection");
        for (PacketId id = 0; id < 1024; ++id) {
            if (id == playSound) continue;
            for (const auto direction : {C2S, S2C}) {
                require(ClassifyPacket({direction, pair, id}) == PacketRoute::UnsupportedProtocolPair,
                        "the PlaySound binding must not enable any other packet");
            }
        }
    }
    for (const auto pair : {ProtocolPair{2193, 2225}, ProtocolPair{2225, 2193}, ProtocolPair{2193, 2193},
                            ProtocolPair{2259, 2259}, ProtocolPair{2193, 0}, ProtocolPair{0, 2259}}) {
        const auto unsupported = ProjectPacket({S2C, pair, playSound}, base, output);
        require(unsupported.route == PacketRoute::UnsupportedProtocolPair && !unsupported.body && output == base,
                "same-format and unknown protocol pairs cannot project PlaySound");
    }
}

} // namespace

void runPreviewBackendProjectionTests() {
    checkNegotiationOwnership();
    checkRouteCategories();
    checkModeledBodies();
    checkTransferProjection(2225);
    checkThirdTransferBinding();
    checkThirdSoundBinding();
}

} // namespace magicstar::tests
