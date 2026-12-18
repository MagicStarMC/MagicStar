#include "MagicStar/PacketAdapters/P2259/P2259Routes.h"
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

constexpr auto kClient = 0x00e7420cU, kNative = 0x5d4a5ee5U;
constexpr auto kJukebox = 0x5fb247a6U, kUnknown = 0xffffffffU;
constexpr auto kBatch = InventoryPacket::StackRequest, kEmbedded = InventoryPacket::PlayerAuthInput;
constexpr auto kPreview = WireModel::P2259, kFixed = WireModel::P2225;
constexpr auto kOpaque = "\x8c\x84\x9d\7"sv; // Same bytes as kClient, outside the block field.

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string craftedItem(std::uint32_t block, std::string_view extra = kOpaque) {
    auto bytes = "\1\1\5stone\2\3\0"s;
    wire::appendVarUInt32(bytes, block);
    wire::appendVarUInt32(bytes, static_cast<std::uint32_t>(extra.size()));
    return bytes.append(extra);
}

std::string request(std::uint32_t block, std::string_view extra = kOpaque) {
    return "\1\1\x12\x14\1"s + craftedItem(block, extra) + "\2\1\3abc\0\0\0\0"s;
}

std::string interaction(std::uint32_t block) {
    auto bytes = "\0\0\0\0\1\2\4\6\1\0\0\xe7\xff\3\0\x80\2\1\x81\1"s;
    wire::appendVarUInt32(bytes, block);
    bytes.append(25, '\0'); // Empty item data and two vectors.
    wire::appendVarUInt32(bytes, block);
    return bytes + "\1\0"s;
}

std::string embedded(const std::string& stack, const std::string& transaction = {}) {
    auto frame = std::string(32, '\0') + (transaction.empty() ? "\1\x48"s : "\2\x44\x48"s);
    frame += "\1\0\0"s + std::string(21, '\0');
    frame += transaction.empty() ? "\0"s : '\1' + transaction;
    return frame + '\1' + stack + std::string(31, '\0');
}

void roundTrip(InventoryPacket packet, const std::string& client, const std::string& native) {
    std::string output;
    require(p2259::ProjectRequest(packet == kBatch ? 147 : 144, client, output) == p2259::Ingress::Projected &&
                output == native, "2259 ingress must convert craft blocks and preserve unrelated bytes");
    const auto project = [&](WireModel source, WireModel target, const std::string& expected) {
        InventoryInputLayout layout, inspected;
        require(ProjectInventoryInput(output, packet, source, target, output, layout) && output == expected &&
                    InspectInventoryInput(expected, packet, target, inspected) &&
                    layout.requests.request_offset == inspected.requests.request_offset &&
                    layout.requests.request_bytes == inspected.requests.request_bytes &&
                    layout.requests.request_count == inspected.requests.request_count &&
                    layout.requests.action_count == inspected.requests.action_count &&
                    layout.transaction.has_value() == inspected.transaction.has_value(),
                "aliased projection must report the target stack range and counts");
        if (const auto& tx = layout.transaction) {
            const auto& wanted = *inspected.transaction;
            require(tx->offset == wanted.offset && tx->bytes == wanted.bytes && tx->block && wanted.block &&
                        tx->block->id == wanted.block->id && tx->block->offset == wanted.block->offset &&
                        tx->block->length == wanted.block->length,
                    "a resized craft result must not change the preceding transaction range or click");
        }
    };
    project(kFixed, kPreview, client);
    project(kPreview, kFixed, native);
}

void checkResults() {
    for (const auto& row : detail::kP2259TerrainReplacements) {
        if (row.target != kJukebox)
            roundTrip(kBatch, '\1' + request(row.target), '\1' + request(row.source));
    }
    const auto batch = [](std::uint32_t block) {
        return '\2' + request(block) + "\5\2\x11\x13\x12\x14\3"s + craftedItem(0) +
               craftedItem(block) + craftedItem(kJukebox) + "\1\0\0\0\0\0"s;
    };
    roundTrip(kBatch, batch(kClient), batch(kNative));
    roundTrip(kEmbedded, embedded(request(kClient)), embedded(request(kNative)));
    roundTrip(kEmbedded, embedded(request(kClient), interaction(kClient)),
              embedded(request(kNative), interaction(kNative)));
    // The interaction grows while the result shrinks.
    roundTrip(kEmbedded, embedded(request(0x53073692U), interaction(kClient)),
              embedded(request(0x07d89310U), interaction(kNative)));
    const auto disc = [](std::uint32_t block) {
        auto stack = request(block);
        stack.replace(1, 1, "\2\x10\x12\1a\1"sv);
        return stack;
    };
    roundTrip(kBatch, '\1' + disc(kClient), '\1' + disc(kNative));
    roundTrip(kEmbedded, embedded(disc(kClient)), embedded(disc(kNative)));
}

void reject(InventoryPacket packet, std::string_view body, BodyDisposition reason, WireModel source = kPreview) {
    auto output = "keep"s;
    InventoryInputLayout layout;
    layout.requests.request_offset = 39;
    const auto target = source == kPreview ? kFixed : kPreview;
    require(ProjectInventoryInput(body, packet, source, target, output, layout).disposition == reason &&
                output == "keep" && layout.requests.request_offset == 39 && !layout.transaction,
            "a failed craft projection must preserve both outputs");
}

void checkRejections() {
    constexpr auto unsupported = BodyDisposition::CannotRepresent;
    for (const auto& row : detail::kP2259TerrainReplacements)
        if (row.target == kJukebox) reject(kBatch, '\1' + request(row.source), unsupported, kFixed);
    for (const auto block : {kUnknown, kNative, 0x1afbb42cU}) {
        reject(kBatch, '\2' + request(kClient) + request(block), unsupported);
        reject(kEmbedded, embedded(request(block), interaction(kClient)), unsupported);
    }
    auto unmapped = request(kUnknown);
    unmapped.replace(1, 1, "\2\x10\x12\1a\1"sv);
    reject(kBatch, '\1' + unmapped, unsupported);
    reject(kEmbedded, embedded(unmapped), unsupported);
    const auto unknown = '\1' + request(kUnknown);
    reject(kBatch, unknown + '\0', BodyDisposition::InvalidBody);
    auto noncanonical = '\1' + request(kClient);
    noncanonical.replace(noncanonical.find(kOpaque), kOpaque.size(), "\x80\0"sv);
    reject(kBatch, noncanonical, BodyDisposition::InvalidBody);
    const auto frame = embedded(request(kClient), interaction(kClient));
    for (std::size_t n = 0; n < frame.size(); ++n)
        reject(kEmbedded, std::string_view(frame).substr(0, n), BodyDisposition::InvalidBody);

    std::vector<StackRequest> descriptions;
    InventoryInputLayout layout;
    std::string output;
    require(ProjectInventoryInput(unknown, kBatch, kPreview, kPreview, output, layout) && output == unknown &&
                DescribeStackRequests(unknown, StackRequestModel::P2259, descriptions) &&
                descriptions.size() == 1 && descriptions[0].actions.size() == 1 &&
                descriptions[0].actions[0].results.size() == 1,
            "same-model replay and descriptions accept structurally valid unknown hashes");
    const auto& item = descriptions[0].actions[0].results[0];
    require(item.block_network_id == kUnknown && item.user_data == kOpaque && item.descriptor.name == "stone" &&
                item.descriptor.metadata == 1 && item.count == 3, "descriptions must retain source fields");
    auto legacy = unknown;
    legacy.replace(3, 2, "\x11\x13"sv);
    require(DescribeStackRequests(legacy, StackRequestModel::Legacy2168And2193, descriptions) &&
                descriptions.at(0).actions.at(0).results.at(0).block_network_id == kUnknown,
            "legacy result descriptions must not depend on the preview palette");
}

void checkBudgets() {
    // Large user data has a three-byte length instead of the empty slice's one byte.
    const std::string padding(kStackRequestBodyBudget - request(kClient, {}).size() - 2, '\0');
    const auto fill = [&](std::uint32_t block, std::size_t spare) {
        return request(block, std::string_view(padding).substr(spare));
    };
    reject(kBatch, '\1' + fill(kClient, 1), BodyDisposition::CapacityExceeded);
    reject(kEmbedded, embedded(fill(kClient, 0)), BodyDisposition::CapacityExceeded);
    reject(kEmbedded, embedded(fill(kClient, 0), interaction(0x53073692U)), BodyDisposition::CapacityExceeded);
    roundTrip(kBatch, '\1' + fill(kClient, 2), '\1' + fill(kNative, 2));
    roundTrip(kEmbedded, embedded(fill(kClient, 1), interaction(kClient)),
              embedded(fill(kNative, 1), interaction(kNative)));
}
} // namespace

void runP2259StackBlocksTests() {
    checkResults();
    checkRejections();
    checkBudgets();
}
} // namespace magicstar::tests
