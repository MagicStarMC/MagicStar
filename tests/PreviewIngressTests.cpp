#include "MagicStar/PacketAdapters/P2259/P2259Movement.h"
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

    auto gamePad = body;
    gamePad[34] = '\3';
    require(p2259::ProjectMovement(previewOnly, projected) && projected == gamePad &&
                p2259::ProjectMovement(body, projected) && projected == body,
            "2259 ingress maps mixed input to GamePad and preserves all block actions");

    auto swap = body;
    swap.replace(32, 2, "\2\x46\x82\1"sv);
    constexpr AdapterKey input{PacketDirection::ClientToServer, {2259, 2225}, 144};
    require(!preview_backend::ProjectPacket(input, swap, projected) && projected == body &&
                p2259::ProjectMovement(swap, swap) && swap == body,
            "only release ingress may remove SwapOffhand, including with aliased input");

    auto combined = previewOnly;
    combined.replace(32, 2, "\3\x80\1\x82\1\x46"sv);
    gamePad.replace(32, 2, "\2\x80\1\x46"sv);
    require(p2259::ProjectMovement(combined, projected) && projected == gamePad,
            "preserve adjacent two-byte flag 64 and flag order when dropping flag 65");
    for (std::size_t length = 0; length < combined.size(); ++length) {
        require(!p2259::ProjectMovement(std::string_view(combined).substr(0, length), projected) &&
                    projected == gamePad,
                "a truncated mixed-input body must not publish a partial projection");
    }
    auto duplicate = combined;
    duplicate.replace(33, 2, "\x82\1"sv);
    auto invalidMode = combined;
    invalidMode[38] = '\6';
    auto unsupportedPlay = combined;
    unsupportedPlay[39] = '\3';
    require(!p2259::ProjectMovement(duplicate, projected) &&
                !p2259::ProjectMovement(invalidMode, projected) &&
                !p2259::ProjectMovement(unsupportedPlay, projected) &&
                !p2259::ProjectMovement(combined + '\0', projected) && projected == gamePad,
            "control downgrade must reject duplicates, invalid modes, unsupported play and trailing bytes");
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
    auto mixedStack = std::string(embedded);
    mixedStack.replace(32, 3, "\2\x82\1\x48\5"sv);
    auto gamePadStack = std::string(embedded);
    gamePadStack[34] = '\3';
    require(p2259::ProjectMovement(mixedStack, output) && output == gamePadStack &&
                !p2259::ProjectMovement(mixedStack.substr(0, mixedStack.size() - 1), output) &&
                output == gamePadStack,
            "preserve the embedded stack request and validate the entire movement tail after it");
    mixedStack.replace(64, 2, "\x10\x12\1a\1"sv);
    require(InspectInventoryInput(mixedStack, InventoryPacket::PlayerAuthInput, WireModel::P2259, layout) &&
                layout.requests.has_action_18 && !p2259::ProjectMovement(mixedStack, output) &&
                output == gamePadStack,
            "removing SwapOffhand cannot make a source-only embedded action representable");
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
