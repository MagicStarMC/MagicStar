#include "MagicStar/PacketAdapters/PreviewBackendProjection.h"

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

} // namespace

void runPreviewBackendProjectionTests() {
    checkNegotiationOwnership();
    checkRouteCategories();
    checkModeledBodies();
}

} // namespace magicstar::tests
