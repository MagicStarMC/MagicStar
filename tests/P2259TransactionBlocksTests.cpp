#include "MagicStar/PacketAdapters/P2259/P2259Routes.h"
#include "MagicStar/PacketAdapters/Preview/PreviewInventoryInput.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace packet_adapters;
using namespace packet_adapters::preview_ingress;
using namespace std::string_literals;
using namespace std::string_view_literals;

constexpr auto kClient = 0x00e7420cU, kNative = 0x5d4a5ee5U;
constexpr auto kJukebox = 0x5fb247a6U, kUnknown = 0xffffffffU;
constexpr auto kStandalone = InventoryPacket::Transaction, kEmbedded = InventoryPacket::PlayerAuthInput;
constexpr auto kPreview = WireModel::P2259, kFixed = WireModel::P2225;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string item(std::uint32_t block) {
    auto bytes = "\xe7\xff\3\0\x80\2\1\x81\1"s;
    wire::appendVarUInt32(bytes, block);
    // The same hash in opaque item data must stay untouched.
    return bytes + "\4\x8c\x84\x9d\7"s;
}

std::string actions(std::uint32_t oldBlock, std::uint32_t newBlock) {
    return "\1\0\1\0\0\2"s + item(oldBlock) + item(newBlock);
}

std::string use(std::uint32_t held, std::uint32_t claim, char action = 0) {
    auto bytes = action + "\1\2\4\6\1\0\0"s + item(held) + std::string(24, '\0');
    wire::appendVarUInt32(bytes, claim);
    return bytes + "\1\0"s;
}

std::string embedded(const std::string& transaction) {
    const auto prefix = std::string(32, '\0') + "\2\x44\x48\1\0\0"s + std::string(21, '\0') + '\1';
    return prefix + transaction + "\1\1\1\x11\x13\0\0\0\0\0"s + std::string(31, '\0');
}

void checkProjection(InventoryPacket packet, std::string input, const std::string& expected) {
    const auto id = packet == kStandalone ? 30 : 144;
    std::string output;
    require(p2259::ProjectRequest(id, input, output) == p2259::Ingress::Projected && output == expected,
            "2259 ingress must project every transaction item and keep opaque fields");
    const auto project = [&](WireModel from, WireModel to, const std::string& target) {
        InventoryInputLayout layout, inspected;
        require(ProjectInventoryInput(output, packet, from, to, output, layout) && output == target &&
                    InspectInventoryInput(target, packet, to, inspected) && layout.transaction && inspected.transaction,
                "aliased transaction projection must round trip in both directions");
        const auto& actual = *layout.transaction;
        const auto& wanted = *inspected.transaction;
        require(actual.offset == wanted.offset && actual.bytes == wanted.bytes && actual.variant == wanted.variant &&
                    actual.action_count == wanted.action_count && actual.block.has_value() == wanted.block.has_value() &&
                    (!actual.block || (actual.block->id == wanted.block->id && actual.block->offset == wanted.block->offset &&
                                       actual.block->length == wanted.block->length)) &&
                    layout.requests.request_offset == inspected.requests.request_offset &&
                    layout.requests.request_bytes == inspected.requests.request_bytes,
                "reported offsets and lengths must match re-reading the target body");
    };
    project(kFixed, kPreview, input);
    project(kPreview, kFixed, expected);
}

void checkItemsAndClaims() {
    for (const auto& row : detail::kP2259TerrainReplacements) {
        if (row.target == kJukebox) continue;
        checkProjection(kStandalone, "\0\0\0"s + actions(row.target, kClient),
                        "\0\0\0"s + actions(row.source, kNative));
    }
    checkProjection(kStandalone, "\0\0\1"s + actions(kJukebox, 0), "\0\0\1"s + actions(kJukebox, 0));
    checkProjection(kStandalone, "\0\0\3\0\x88\1\2\0\0"s + item(kClient) + std::string(24, '\0'),
                    "\0\0\3\0\x88\1\2\0\0"s + item(kNative) + std::string(24, '\0'));
    checkProjection(kStandalone, "\0\0\4\0\0\0"s + item(kClient) + std::string(13, '\0'),
                    "\0\0\4\0\0\0"s + item(kNative) + std::string(13, '\0'));
    // Click-air still carries a held item, but its claim field is a placeholder.
    checkProjection(kStandalone, "\0\0\2\0"s + use(kClient, kClient, 2),
                    "\0\0\2\0"s + use(kNative, kClient, 2));
    for (const auto claim : {kClient, kJukebox, kUnknown}) {
        const auto source = actions(kClient, kClient) + use(kClient, claim, 4);
        const auto target = actions(kNative, kNative) + use(kNative, claim == kClient ? kNative : claim, 4);
        checkProjection(kStandalone, "\0\0\2"s + source, "\0\0\2"s + target);
        checkProjection(kEmbedded, embedded("\0\0"s + source), embedded("\0\0"s + target));
    }
    auto mixed = embedded("\0\0\0"s + use(kClient, kClient));
    mixed.replace(32, 4, "\3\x82\1\x44\x48\5"sv);
    auto gamePad = embedded("\0\0\0"s + use(kNative, kNative));
    gamePad[35] = '\3';
    p2259::SwapOffhandObservation observation;
    require(p2259::ProjectRequest(144, mixed, mixed, 0, &observation) == p2259::Ingress::Projected &&
                mixed == gamePad && observation.removed && observation.itemInteraction && observation.stackRequest,
            "GamePadAndMouse and SwapOffhand fallback must also convert the embedded transaction");
    require(p2259::ProjectRequest(4, {}, mixed, 0, &observation) == p2259::Ingress::Original &&
                !observation.removed && !observation.itemInteraction && !observation.stackRequest,
            "unrelated frames must not reuse movement observations");
}

void checkRejections() {
    auto output = "keep"s;
    InventoryInputLayout layout;
    layout.requests.request_offset = 73;
    const auto reject = [&](std::string_view frame, InventoryPacket packet, BodyDisposition reason, WireModel source = kPreview) {
        const auto target = source == kPreview ? kFixed : kPreview;
        require(ProjectInventoryInput(frame, packet, source, target, output, layout).disposition == reason &&
                    output == "keep" && !layout.transaction && layout.requests.request_offset == 73,
                "a failed transaction must preserve output bytes and layout");
    };
    constexpr auto unsupported = BodyDisposition::CannotRepresent;
    for (const auto block : {kUnknown, kNative, 0x1afbb42cU}) {
        reject("\0\0\0"s + actions(block, 0), kStandalone, unsupported);
        reject("\0\0\0"s + actions(kClient, block), kStandalone, unsupported);
        reject(embedded("\0\0\0"s + use(block, kClient)), kEmbedded, unsupported);
    }
    for (const auto& row : detail::kP2259TerrainReplacements)
        if (row.target == kJukebox)
            reject("\0\0\2\0"s + use(row.source, kJukebox), kStandalone, unsupported, kFixed);
    const auto bad = "\0\0\2"s + actions(kClient, kUnknown) + use(kClient, kClient);
    reject(bad + '\0', kStandalone, BodyDisposition::InvalidBody);
    const auto frame = embedded("\0\0"s + actions(kClient, kClient) + use(kClient, kClient));
    for (std::size_t n = 0; n < frame.size(); ++n)
        reject(std::string_view(frame).substr(0, n), kEmbedded, BodyDisposition::InvalidBody);

    const auto padded = [](const std::string& fields, std::size_t size) {
        auto header = "\0\1\1\0"s;
        const auto length = static_cast<std::uint32_t>(size - fields.size() - 7);
        wire::appendVarUInt32(header, length);
        return header.append(length, '\0') + fields;
    };
    const auto source = actions(kClient, kClient) + use(kClient, kJukebox);
    const auto target = actions(kNative, kNative) + use(kNative, kJukebox);
    for (const auto size : {kTransactionBodyBudget - 2, kTransactionBodyBudget}) {
        reject(padded('\2' + source, size), kStandalone, BodyDisposition::CapacityExceeded);
        reject(embedded(padded(source, size)), kEmbedded, BodyDisposition::CapacityExceeded);
    }
    checkProjection(kEmbedded, embedded(padded(source, kTransactionBodyBudget - 3)),
                    embedded(padded(target, kTransactionBodyBudget)));
    require(ProjectInventoryInput(bad, kStandalone, kPreview, kPreview, output, layout) && output == bad,
            "inspection and same-model replay do not need target mappings");
}
} // namespace

void runP2259TransactionBlocksTests() {
    checkItemsAndClaims();
    checkRejections();
}
} // namespace magicstar::tests
