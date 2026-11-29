#include "MagicStar/PacketAdapters/Preview/PreviewInventoryInput.h"

#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace magicstar::tests {
namespace {

using namespace packet_adapters;
using namespace packet_adapters::preview_ingress;
using namespace std::string_literals;
using namespace std::string_view_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkMovement() {
    // Archived 2225 block-action input with the common movement layout.
    const auto body =
        "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
        "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
        "\x01\x46\x01\x00\x02\x00\x00\x00\x00\x00\x00\x00\x00\x01\x00\x00"
        "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x05\x00\x02"
        "\x80\x01\x04\x02\x02\x02\x80\x01\x04\x02\x24\x02\x80\x01\x04\x02"
        "\x34\x02\x80\x01\x04\x02\x36\x02\x80\x01\x04\x02\x00\x00\x00\x00"
        "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
        "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"s;
    auto projected = "prefix" + body;
    P2225OrdinaryPlayerAuthInputLayout layout;
    require(ProjectOrdinaryMovement(std::string_view(projected).substr(6), WireModel::P2225,
                                   WireModel::P2259, projected, layout) &&
                projected == body && layout.inputMode == 1,
            "preserve the full ordinary movement body across the preview layouts");

    auto previewOnly = body;
    previewOnly[34] = '\5';
    require(InspectOrdinaryMovement(previewOnly, WireModel::P2259, layout) && layout.inputMode == 5,
            "the preview model accepts GamePadAndMouse during inspection");
    require(ProjectOrdinaryMovement(previewOnly, WireModel::P2259, WireModel::P2225, projected, layout).disposition ==
                BodyDisposition::CannotRepresent &&
                InspectOrdinaryMovement(previewOnly, WireModel::P2225, layout).disposition ==
                    BodyDisposition::InvalidBody &&
                projected == body && layout.inputMode == 5,
            "preview-only movement must keep both outputs unchanged on refusal");
    require(ProjectOrdinaryMovement(body + '\0', WireModel::P2225, WireModel::P2259,
                                   projected, layout).disposition == BodyDisposition::InvalidBody &&
                projected == body && layout.inputMode == 5,
            "ordinary projection must validate the end of the movement body");
}

void checkStackRequest() {
    constexpr auto shared = "\1\1\1\x11\x13\0\0\0\0\0"sv;
    constexpr auto changedAction = "\1\1\1\x10\x12\x01" "a\x01\0\0\0\0\0"sv;
    constexpr auto changedContainer = "\1\1\1\3\3\1\x43\0\1\1\0\0\0\0\0\0\0\0\0"sv;
    std::string output = "older";
    InventoryInputLayout layout;
    require(ProjectInventoryInput(shared, InventoryPacket::StackRequest, WireModel::P2225, WireModel::P2259,
                                  output, layout) &&
                output == shared && layout.requests.request_count == 1 && layout.requests.action_count == 1,
            "preserve a complete stack request with shared selectors");
    for (const auto body : {changedAction, changedContainer}) {
        InventoryInputLayout inspected;
        require(InspectInventoryInput(body, InventoryPacket::StackRequest, WireModel::P2259, inspected) &&
                    ProjectInventoryInput(body, InventoryPacket::StackRequest, WireModel::P2259, WireModel::P2225,
                                          output, layout).disposition == BodyDisposition::CannotRepresent &&
                    output == shared && !layout.requests.has_action_18 && !layout.requests.changed_containers.front(),
                "source-only stack actions and containers are valid for inspection and cannot be projected");
    }
    require(InspectInventoryInput(shared.substr(0, shared.size() - 1), InventoryPacket::StackRequest,
                                  WireModel::P2225, layout).disposition == BodyDisposition::InvalidBody &&
                ProjectInventoryInput(std::string(kStackRequestBodyBudget + 1, '\0'), InventoryPacket::StackRequest,
                                      WireModel::P2225, WireModel::P2259, output, layout).disposition ==
                    BodyDisposition::CapacityExceeded &&
                output == shared && layout.requests.request_count == 1,
            "malformed or over-budget requests preserve both outputs");
    std::vector<StackRequest> descriptions;
    constexpr auto legacy = "\1\1\1\x10\x12\0\0\0\0\0"sv;
    require(DescribeStackRequests(legacy, StackRequestModel::Legacy2168And2193, descriptions) &&
                descriptions.size() == 1 && descriptions.front().id == -1 &&
                descriptions.front().actions.front().wire_selector == 18 &&
                descriptions.front().actions.front().native_selector == 19,
            "legacy description retains old selectors and reports the matching native selector");
    require(!DescribeStackRequests(legacy.substr(0, 6), StackRequestModel::Legacy2168And2193, descriptions) &&
                descriptions.front().actions.front().wire_selector == 18,
            "an incomplete description must preserve the previous one");
}

void checkInventoryForms() {
    constexpr auto emptyTransaction = "\0\0\0\0"sv;
    constexpr auto embedded =
        "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x42"
        "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
        "\x01\x48\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x00\x00"
        "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x01\x01\x11\x13"
        "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
        "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
        "\x00\x00\x00\x00"sv;
    std::string output(embedded);
    InventoryInputLayout layout;
    require(ProjectInventoryInput(output, InventoryPacket::PlayerAuthInput, WireModel::P2225, WireModel::P2259,
                                  output, layout) &&
                output == embedded && layout.requests.request_count == 1 && !layout.transaction,
            "project the stack embedded in 144 and preserve aliased output");
    require(ProjectInventoryInput(emptyTransaction, InventoryPacket::Transaction, WireModel::P2225, WireModel::P2259,
                                  output, layout) && output == emptyTransaction && layout.transaction &&
                layout.transaction->variant == 0 && layout.transaction->bytes == emptyTransaction.size() &&
                layout.requests.request_count == 0,
            "the standalone transaction projection returns its own complete body layout");
}

} // namespace

void runPreviewIngressTests() {
    checkMovement();
    checkStackRequest();
    checkInventoryForms();
}

} // namespace magicstar::tests
