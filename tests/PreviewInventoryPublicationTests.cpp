#include "MagicStar/PacketAdapters/Preview/PreviewInventoryPublication.h"

#include <array>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace packet_adapters::preview_inventory;
using namespace std::string_literals;
using namespace std::string_view_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkSharedPublications(char name) {
    const std::string container{name, 1, 0, 0, 0, 0};
    const auto item = std::string(8, '\0');
    struct Fixture {
        PublicationPacket packet;
        std::string bytes;
    };
    const std::array fixtures{
        Fixture{PublicationPacket::InventoryContent, "\0\0"s + container + item},
        Fixture{PublicationPacket::InventorySlot, "\0\0\1"s + container + '\0' + item},
        Fixture{PublicationPacket::StackResponse, "\1\0\0\1\1"s + container + '\0'},
        Fixture{PublicationPacket::ContainerCleanup, '\1' + container},
    };
    for (const auto& fixture : fixtures) {
        PublicationSummary summary;
        auto output = "prefix" + fixture.bytes;
        require(ProjectPublication(std::string_view(output).substr(6), fixture.packet, WireModel::P2225,
                                   WireModel::P2259, output, summary) &&
                    output == fixture.bytes && summary.container_count == 1 &&
                    summary.dynamic_id_count == 1 && summary.zero_dynamic_id_count == 1 &&
                    summary.names[name],
                "shared publication preserves a present zero dynamic ID and all body bytes");
        require(ProjectPublication(output, fixture.packet, WireModel::P2259, WireModel::P2225, output, summary) &&
                    output == fixture.bytes,
                "shared output must decode and project back byte-identically");

        const auto invalid = fixture.bytes + '\0';
        require(ProjectPublication(invalid, fixture.packet, WireModel::P2225, WireModel::P2259,
                                   output, summary).disposition == BodyDisposition::InvalidBody &&
                    output == fixture.bytes && summary.container_count == 1 && summary.names[name],
                "a trailing byte must preserve both projected body and summary");
    }
}

void checkStackDecision() {
    constexpr auto decision = "\1\x09\1\0"sv;
    constexpr auto unsupported = "\1\x44\1\0"sv;
    PublicationSummary summary;
    std::string output;
    require(ProjectPublication(decision, PublicationPacket::StackResponse, WireModel::P2225,
                               WireModel::P2259, output, summary) &&
                output == decision && summary.container_count == 0,
            "preserve the native rejection status and request ID without adding inventory updates");
    require(ProjectPublication(unsupported, PublicationPacket::StackResponse, WireModel::P2259,
                               WireModel::P2225, output, summary).disposition == BodyDisposition::InvalidBody &&
                output == decision && summary.container_count == 0,
            "retain source status validation and the previous output");
}

std::string cleanup(std::uint32_t count, std::uint8_t container) {
    std::string body;
    packet_adapters::wire::appendVarUInt32(body, count);
    for (std::uint32_t index = 0; index < count; ++index) {
        body.push_back(static_cast<char>(container));
        body.push_back('\0');
    }
    return body;
}

void checkCleanupPublication() {
    constexpr auto packet = PublicationPacket::ContainerCleanup;
    constexpr auto mixed = "\3\x42\0\x42\1\0\0\0\0\x42\1\1\2\3\4"sv;
    PublicationSummary summary;
    std::string output;
    require(ProjectPublication(mixed, packet, WireModel::P2225, WireModel::P2259, output, summary) &&
                output == mixed && summary.container_count == 3 &&
                summary.dynamic_id_count == 2 && summary.zero_dynamic_id_count == 1,
            "cleanup retains absent, zero and nonzero dynamic IDs as distinct source fields");

    const auto virtualContainer = cleanup(1, 71);
    PublicationSummary preview;
    require(InspectPublication(virtualContainer, packet, WireModel::P2259, preview) &&
                preview.container_count == 1 && preview.names[71] &&
                InspectPublication(virtualContainer, packet, WireModel::P2225, preview).disposition ==
                    BodyDisposition::InvalidBody && preview.names[71],
            "container 71 exists in the preview model only");
    require(ProjectPublication(virtualContainer, packet, WireModel::P2259, WireModel::P2225,
                               output, summary).disposition == BodyDisposition::CannotRepresent &&
                output == mixed && summary.container_count == 3 && !summary.names[71],
            "source-specific container semantics must not be projected");

    const auto atLimit = cleanup(1000, 66);
    require(ProjectPublication(atLimit, packet, WireModel::P2225, WireModel::P2259, output, summary) &&
                output == atLimit && summary.container_count == 1000,
            "the preview cleanup limit is inclusive");
    const auto aboveLimit = cleanup(1001, 66);
    require(InspectPublication(aboveLimit, packet, WireModel::P2225, preview) &&
                preview.container_count == 1001 &&
                InspectPublication(aboveLimit, packet, WireModel::P2259, summary).disposition ==
                    BodyDisposition::CapacityExceeded &&
                ProjectPublication(aboveLimit, packet, WireModel::P2225, WireModel::P2259,
                                   output, summary).disposition == BodyDisposition::CapacityExceeded &&
                output == atLimit && summary.container_count == 1000,
            "the preview cleanup cap applies to either preview side and preserves outputs on refusal");
    const auto disc = cleanup(1001, 67);
    require(ProjectPublication(disc, packet, WireModel::P2225, WireModel::P2259,
                               output, summary).disposition == BodyDisposition::CapacityExceeded,
            "disc press cleanup must observe the preview capacity limit");
    require(ProjectPublication(disc.substr(0, disc.size() - 1), packet, WireModel::P2225,
                               WireModel::P2259, output, summary).disposition == BodyDisposition::InvalidBody,
            "consume the full body before interpreting container semantics");
    require(ProjectPublication(std::string(packet_adapters::kP2225InventoryBodyBudget + 1, '\0'),
                               packet, WireModel::P2225, WireModel::P2259, output, summary).disposition ==
                BodyDisposition::CapacityExceeded && output == atLimit && summary.container_count == 1000,
            "reject a body over the local allocation budget first");
}

} // namespace

void runPreviewInventoryPublicationTests() {
    for (char name = 66; name <= 70; ++name) checkSharedPublications(name);
    checkStackDecision();
    checkCleanupPublication();
}

} // namespace magicstar::tests
