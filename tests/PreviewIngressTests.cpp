#include "MagicStar/PacketAdapters/P2259/P2259Movement.h"
#include "MagicStar/PacketAdapters/Preview/PreviewInventoryInput.h"
#include "MagicStar/Runtime/P2259OffhandSwap.h"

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

void checkSwapLifetime() {
    constexpr P2259OffhandSwap::Hands equipped{12, 2, 345, true};
    P2259OffhandSwap first;
    first.observe(0, 7, equipped);
    require(!first.claim(7), "reject the uninitialized input tick");
    first.observe(100, 7, std::nullopt);
    first.observe(99, 7, equipped);
    require(!first.claim(7), "a past movement cannot be replayed with a swap");
    first.observe(101, 8, equipped);
    require(first.claim(8) == equipped && !first.claim(8), "a claim consumes the swap before any native work");
    require(!first.takeRefresh(9), "a failed packet check must not cause an inventory resend");
    first.submitted(equipped);
    require(!first.takeRefresh(8), "allow BDS to process the exchange before sending inventory");
    first.observe(102, 8, equipped);
    require(first.takeRefresh(9) == equipped.runtimeId && !first.takeRefresh(9),
            "later movement cannot lose or repeat the single authoritative update");
    require(!first.claim(9), "do not queue a second swap in the same level tick");
    first.observe(102, 9, equipped);
    require(!first.claim(9), "a duplicate client input cannot retry a suppressed swap");
    first.observe(103, 9, equipped);
    require(first.claim(10) == equipped, "allow an immediate receive across one tick boundary");
    first.observe(104, 11, equipped);
    require(!first.claim(13) && !first.claim(11), "a stale claim is terminal");
    first.observe(105, 14, equipped);
    first.observe(106, 14, std::nullopt);
    require(!first.claim(14), "later movement supersedes any pending input");
    first.observe(107, 15, equipped);
    const auto claimed = first.claim(15);
    using Hands = P2259OffhandSwap::Hands;
    require(claimed == equipped && claimed != Hands{12, 3, 345, true} &&
                claimed != Hands{12, 2, 346, true} && claimed != Hands{12, 2, 345, false} &&
                claimed != Hands{13, 2, 345, true},
            "retain slot, stack, hand and player at the time of input");
    first.observe(108, 16, equipped);
    require(first.claim(16) == equipped, "the old peer can finish its own exchange");
    first.submitted(equipped);
    P2259OffhandSwap replacement;
    require(!replacement.takeRefresh(17), "a reconnect cannot inherit an inventory resend");
    require(!replacement.claim(16), "a replacement peer cannot inherit an earlier input");
    replacement.observe(1, 15, equipped);
    require(replacement.claim(15) == equipped, "a new peer has an independent client clock");
}

void checkSneakCycle(std::string const& blockAction) {
    // Keep the block-action tail while the input tick crosses the one-byte boundary.
    constexpr std::size_t flagsOffset = 32, modeOffset = 34, tickOffset = 45;
    constexpr auto pressed = "\x06\x10\x12\x36\x46\x7e\x80\x01"sv;
    constexpr auto held = "\x04\x10\x12\x46\x80\x01"sv;
    constexpr auto released = "\x03\x38\x46\x7c"sv;
    for (unsigned tick = 120; tick <= 142; ++tick) {
        const auto flags = tick == 120 ? pressed : tick == 142 ? released : held;
        auto expected = blockAction.substr(0, flagsOffset);
        expected.append(flags);
        expected.append(blockAction, modeOffset, tickOffset - modeOffset);
        wire::appendVarUInt32(expected, tick);
        expected.append(blockAction, tickOffset + 1);
        auto input = expected;
        if (tick == 128) {
            ++input[flagsOffset];
            input.insert(flagsOffset + flags.size(), "\x82\x01"sv);
        }
        p2259::SwapOffhandObservation observation;
        std::string projected;
        P2225OrdinaryPlayerAuthInputLayout layout;
        require(p2259::ProjectMovement(input, projected, &observation) && projected == expected &&
                    observation.removed == (tick == 128) &&
                    InspectOrdinaryMovement(projected, WireModel::P2225, layout) && layout.clientTick == tick &&
                    layout.flags[27] == (tick == 120) && layout.flags[63] == (tick == 120) &&
                    layout.flags[8] == (tick < 142) && layout.flags[64] == (tick < 142) &&
                    layout.flags[28] == (tick == 142) && layout.flags[62] == (tick == 142),
                "a mid-hold exchange must preserve sneak press, hold, release and block action ticks");
    }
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
    checkSneakCycle(body);
    auto projected = "prefix" + body;
    P2225OrdinaryPlayerAuthInputLayout layout;
    require(ProjectOrdinaryMovement(std::string_view(projected).substr(6), WireModel::P2225,
                                   WireModel::P2259, projected, layout) &&
                projected == body && layout.inputMode == 1 && layout.clientTick == 1,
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
    p2259::SwapOffhandObservation observation;
    constexpr AdapterKey input{PacketDirection::ClientToServer, {2259, 2225}, 144};
    require(!preview_backend::ProjectPacket(input, swap, projected) && projected == body &&
                p2259::ProjectMovement(swap, swap, &observation) && swap == body && observation.removed &&
                !observation.itemInteraction && !observation.stackRequest,
            "only release ingress may remove SwapOffhand, including with aliased input");
    require(p2259::ProjectMovement(body, projected, &observation) && !observation.removed &&
                p2259::ProjectMovement(previewOnly, projected, &observation) && !observation.removed,
            "ordinary movement and input mode fallback must not report a swap");

    auto combined = previewOnly;
    combined.replace(32, 2, "\3\x80\1\x82\1\x46"sv);
    gamePad.replace(32, 2, "\2\x80\1\x46"sv);
    require(p2259::ProjectMovement(combined, projected, &observation) && projected == gamePad &&
                observation.removed && !observation.itemInteraction && !observation.stackRequest,
            "preserve adjacent two-byte flag 64 and flag order when dropping flag 65");
    for (std::size_t length = 0; length < combined.size(); ++length) {
        require(!p2259::ProjectMovement(std::string_view(combined).substr(0, length), projected, &observation) &&
                    !observation.removed &&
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
    std::string output = "older";
    InventoryInputLayout layout;
    require(ProjectInventoryInput(shared, InventoryPacket::StackRequest, WireModel::P2225, WireModel::P2259,
                                  output, layout) &&
                output == shared && layout.requests.request_count == 1 && layout.requests.action_count == 1,
            "preserve a complete stack request with shared selectors");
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

void checkDiscPress() {
    constexpr auto packet = InventoryPacket::StackRequest;
    constexpr auto current = WireModel::P2259;
    constexpr auto native = WireModel::P2225;
    // Both Go writers encode request -3 with CraftDiscPress and four Drop sources.
    auto batch = "\1\5\5\x10\x12\x0a" "record.cat\2"s;
    for (char slot = 67; slot <= 70; ++slot) batch.append({3, 3, 1, slot, 0, 0, 1, 0, 0, 0, 0});
    batch.append(5, '\0');
    InventoryInputLayout layout;
    std::string output;
    require(ProjectInventoryInput(batch, packet, current, native, output, layout) && output == batch &&
                layout.requests.has_action_18 && layout.requests.action_count == 5 &&
                layout.requests.changed_containers == ChangedContainers{true, true, true, true, false} &&
                ProjectInventoryInput(output, packet, native, current, output, layout) && output == batch,
            "preserve disc press operands, request ID and all four containers in both directions");
    std::vector<StackRequest> requests;
    auto oldDrop = "\1\1\1\3\3\1\x42\0\1\1\0\0\0\0\0\0\0\0\0"s;
    require(DescribeStackRequests(oldDrop, StackRequestModel::Legacy2168And2193, requests) &&
                requests.size() == 1,
            "legacy drops accept container 66");
    oldDrop[6] = 67;
    require(!DescribeStackRequests(oldDrop, StackRequestModel::Legacy2168And2193, requests) &&
                !DescribeStackRequests(batch, StackRequestModel::Legacy2168And2193, requests),
            "legacy requests cannot borrow disc press containers or the new action payload");
    auto virtualSlot = batch;
    virtualSlot[virtualSlot.size() - 13] = 71;
    require(ProjectInventoryInput(virtualSlot, packet, current, native, output, layout).disposition ==
                BodyDisposition::CannotRepresent &&
                ProjectInventoryInput(virtualSlot, packet, native, current, output, layout).disposition ==
                    BodyDisposition::InvalidBody && output == batch && !layout.requests.changed_containers.back(),
            "refuse a virtual container in the final action without publishing a partial batch");
    for (auto const& invalid : {std::string(batch).replace(4, 1, "\x13"sv),
                                std::string(batch).replace(5, 1, "\x81\2"sv),
                                std::string(batch).replace(16, 1, "\0"sv), batch + '\0'}) {
        require(ProjectInventoryInput(invalid, packet, current, native, output, layout).disposition ==
                    BodyDisposition::InvalidBody && output == batch && layout.requests.action_count == 5,
                "reject selector mismatch, oversized track ID, zero craft count and trailing bytes");
    }
    auto slots = "\5\1\4\x43\1\0\x44\1\1\x45\1\2\x46\1\3\0\0"s;
    require(ProjectInventoryInput(slots, InventoryPacket::Transaction, current, native, output, layout) &&
                output == slots && layout.transaction &&
                layout.transaction->changed_containers == ChangedContainers{true, true, true, true, false},
            "transaction legacy slots also use the shared disc press container names");
    auto invalidSlots = slots;
    invalidSlots[12] = 71;
    require(ProjectInventoryInput(invalidSlots, InventoryPacket::Transaction, current, native, output, layout)
                    .disposition == BodyDisposition::CannotRepresent && output == slots,
            "refuse a preview-only slot inside a transaction");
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
    p2259::SwapOffhandObservation observation;
    require(p2259::ProjectMovement(mixedStack, output, &observation) && output == gamePadStack &&
                observation.removed && !observation.itemInteraction && observation.stackRequest &&
                !p2259::ProjectMovement(mixedStack.substr(0, mixedStack.size() - 1), output, &observation) &&
                !observation.removed && !observation.stackRequest &&
                output == gamePadStack,
            "preserve the embedded stack request and validate the entire movement tail after it");
    mixedStack.replace(64, 2, "\x10\x12\1a\1"sv);
    gamePadStack.replace(62, 2, "\x10\x12\1a\1"sv);
    mixedStack.replace(32, 5, "\4\x38\x48\x7c\x82\1\5"sv);
    gamePadStack.replace(32, 3, "\3\x38\x48\x7c\3"sv);
    require(InspectInventoryInput(mixedStack, InventoryPacket::PlayerAuthInput, WireModel::P2259, layout) &&
                layout.requests.has_action_18 && p2259::ProjectMovement(mixedStack, output, &observation) &&
                observation.removed && observation.stackRequest && !observation.itemInteraction &&
                output == gamePadStack && !p2259::ProjectMovement(mixedStack + '\0', output, &observation) &&
                !observation.removed && !observation.stackRequest && output == gamePadStack,
            "preserve sneak release and disc press while suppressing the simultaneous offhand swap");
    require(ProjectInventoryInput(emptyTransaction, InventoryPacket::Transaction, WireModel::P2225, WireModel::P2259,
                                  output, layout) && output == emptyTransaction && layout.transaction &&
                layout.transaction->variant == 0 && layout.transaction->bytes == emptyTransaction.size() &&
                layout.requests.request_count == 0,
            "the standalone transaction projection returns its own complete body layout");
}

} // namespace

void runPreviewIngressTests() {
    checkSwapLifetime();
    checkMovement();
    checkStackRequest();
    checkDiscPress();
    checkInventoryForms();
}

} // namespace magicstar::tests
