#include "MagicStar/PacketAdapters/P2259/P2259ActorBlocks.h"
#include "MagicStar/Runtime/MinecartIdentities.h"
#include "fixtures/ChestMinecartAddActor.h"
#include "fixtures/SeatedPlayer.h"

#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {
using namespace packet_adapters;
using namespace std::string_view_literals;

constexpr auto noSeat = "\0"sv;
constexpr auto changed = 0x07d89310U;
constexpr auto projected = 0x53073692U;
constexpr auto jukebox = 0x5fb247a6U;

std::string item(std::uint32_t block) {
    std::string bytes("\xe7\xff\3\0\x81\1\1\xa1\2"sv);
    wire::appendVarUInt32(bytes, block);
    return bytes.append("\5\0\x90\xa6\xe2\x3e"sv);
}

std::string integerField(char key, std::uint32_t bits) {
    std::string field(1, key);
    field.append("\2\2"sv);
    wire::appendVarUInt32(field, (bits & 0x80000000U) ? ~(bits * 2) : bits * 2);
    return field;
}

std::string metadata(std::initializer_list<std::string_view> fields) {
    std::string bytes;
    wire::appendVarUInt32(bytes, static_cast<std::uint32_t>(fields.size()));
    for (auto field : fields) bytes.append(field);
    return bytes;
}

std::string actor(std::string_view type, std::string_view fields, std::string_view seat = noSeat) {
    std::string body("\5\x82\1"sv);
    wire::appendVarUInt32(body, static_cast<std::uint32_t>(type.size()));
    body.append(type).append(41, '\0'); // Ten floats and an empty attribute list.
    return body.append(fields).append("\1\3\4\0\0"sv).append(seat);
}

std::string drop(std::string_view stack, std::string_view fields = "\0"sv) {
    std::string body("\5\x82\1"sv);
    body.append(stack).append(24, '\0').append(fields).push_back('\1');
    return body;
}

std::string delta(std::string_view fields) {
    std::string body("\x82\1"sv);
    return body.append(fields).append("\1\3\4\0\x96\1"sv);
}

void expectProjected(PacketId id, std::string_view body, std::string_view expected) {
    std::string output = "keep";
    if (!p2259::HandlesActorBlocks(id) || !p2259::ProjectActorBlocks(id, body, output) || output != expected)
        throw std::runtime_error("incorrect 2259 actor projection for packet " + std::to_string(id));
}

void expectRejected(PacketId id, std::string_view body) {
    std::string output = "keep";
    if (p2259::ProjectActorBlocks(id, body, output) || output != "keep")
        throw std::runtime_error("unexpected 2259 actor projection or partial write for packet " + std::to_string(id));
}

void checkBoundaries(PacketId id, const std::string& body) {
    for (std::size_t n = 0; n < body.size(); ++n) expectRejected(id, std::string_view(body).substr(0, n));
    expectRejected(id, body + '\0');
}
} // namespace

void runP2259ActorBlocksTests() {
    using fixtures::blockSeat;
    using fixtures::playerWithBlockSeat;
    constexpr auto cart = "minecraft:chest_minecart"sv;
    constexpr auto opaque = "\x90\1\4\4\4\x90\xa6\xe2\x3e"sv; // A string under a key newer than 143.
    const auto seat = blockSeat(2);
    const auto ambiguous = integerField(16, changed);
    const auto unrelated = integerField(17, changed);

    for (const auto& row : detail::kP2259TerrainReplacements) {
        const auto before = metadata({integerField(16, row.source), opaque, integerField(23, row.source)});
        if (row.target == jukebox) {
            expectProjected(12, playerWithBlockSeat(seat, item(row.source)), playerWithBlockSeat(noSeat, 0));
            expectRejected(15, drop(item(row.source)));
            expectProjected(13, actor(cart, before), actor(cart, metadata({opaque})));
            expectProjected(39, delta(before), delta(metadata({integerField(16, row.source), opaque})));
            continue;
        }
        const auto mapped = integerField(23, row.target);
        const auto after = metadata({integerField(16, row.source), opaque, mapped});
        expectProjected(12, playerWithBlockSeat(seat, item(row.source)), playerWithBlockSeat(noSeat, item(row.target)));
        expectProjected(13, actor(cart, before), actor(cart, metadata({integerField(16, row.target), opaque, mapped})));
        expectProjected(15, drop(item(row.source), before), drop(item(row.target), after));
        expectProjected(39, delta(before), delta(after));
    }

    const auto fields = metadata({ambiguous, unrelated, opaque, integerField(23, changed)});
    const auto mapped = metadata({ambiguous, unrelated, opaque, integerField(23, projected)});
    const auto mappedCart = metadata({integerField(16, projected), unrelated, opaque, integerField(23, projected)});
    expectProjected(13, actor(cart, fields, seat), actor(cart, mappedCart));
    expectProjected(13, actor("minecraft:horse", fields, blockSeat(0)), actor("minecraft:horse", mapped));
    MinecartIdentities minecarts;
    minecarts.publish(-3, 130, cart);
    auto identity = minecarts.find(130);
    std::string update;
    if (!identity || !p2259::ProjectActorBlocks(39, delta(fields), update, &identity->display) ||
        update != delta(mappedCart))
        throw std::runtime_error("2259 minecart display delta did not follow its spawn mapping");
    const P2225MinecartDisplayActor other{131, cart};
    update = "keep";
    if (p2259::ProjectActorBlocks(39, delta(fields), update, &other) || update != "keep")
        throw std::runtime_error("2259 minecart identity crossed runtime IDs");
    minecarts.publish(-3, 130, "minecraft:horse");
    if (minecarts.contains(identity) || minecarts.find(130))
        throw std::runtime_error("2259 reused actor IDs retained a stale display mapping");
    expectProjected(39, delta(fields), delta(mapped));
    for (auto type : {"minecraft:horse", "custom:minecart"})
        expectProjected(13, actor(type, fields), actor(type, mapped));
    for (auto type : {"minecraft:minecart", "minecraft:tnt_minecart", "minecraft:hopper_minecart",
                      "minecraft:command_block_minecart"})
        expectProjected(13, actor(type, fields), actor(type, mappedCart));
    expectProjected(13, fixtures::kChestMinecartAddActor, fixtures::kChestMinecartAddActor);
    for (auto block : {0U, jukebox}) {
        const auto body = drop(item(block), metadata({integerField(23, block), "\20\0\0\7"sv}));
        expectProjected(15, body, body);
    }
    const auto player = [](std::string_view seat, std::uint32_t block, std::string_view fields) {
        auto body = fixtures::playerWithBlockSeat(seat, item(block));
        detail::P2225ActorEnvelope parsed;
        if (detail::ReadP2225AddPlayer(body, parsed) != P2225ActorDataConversionStatus::Converted)
            throw std::runtime_error("invalid 2225 player fixture");
        body.replace(parsed.metadata_offset, parsed.metadata_end - parsed.metadata_offset, fields);
        return body;
    };
    auto inPlace = player(blockSeat(0), changed, fields);
    if (!p2259::ProjectActorBlocks(12, inPlace, inPlace) || inPlace != player(noSeat, projected, mapped))
        throw std::runtime_error("2259 AddPlayer lost its device suffix or equipment when projected in place");

    constexpr auto unknown = 0xffffffffU;
    expectProjected(12, playerWithBlockSeat(noSeat, item(unknown)), playerWithBlockSeat(noSeat, 0));
    expectRejected(15, drop(item(unknown)));
    expectProjected(39, delta(metadata({integerField(23, unknown), opaque})), delta(metadata({opaque})));
    auto invalidPresence = seat;
    invalidPresence.front() = '\2';
    expectRejected(13, actor(cart, fields, invalidPresence));
    expectRejected(13, actor(cart, fields, blockSeat(3)));
    expectRejected(12, playerWithBlockSeat(blockSeat(3), item(changed)));
    expectRejected(39, delta("\1\27\2\1\0"sv)); // Mismatched type and selector.
    expectRejected(39, delta("\1\27\11\11\0"sv));
    expectRejected(39, delta("\1\27\2\2\x80\0"sv));
    expectRejected(15, drop("\1\0\1\0\0\2\0\0"sv));
    expectRejected(31, drop(item(changed)));
    checkBoundaries(12, playerWithBlockSeat(seat, item(changed)));
    checkBoundaries(13, actor(cart, fields));
    checkBoundaries(13, actor(cart, fields, seat));
    checkBoundaries(15, drop(item(changed), fields));
    checkBoundaries(39, delta(fields));

    // The item hash grows by one byte and the opaque payload length takes four bytes.
    const auto paddedDrop = [](std::uint32_t block, std::size_t size) {
        std::string stack("\7\0\1\0\0\0"sv);
        wire::appendVarUInt32(stack, block);
        const auto length = size - drop(stack).size() - 4;
        wire::appendVarUInt32(stack, static_cast<std::uint32_t>(length));
        return drop(stack.append(length, '\0'));
    };
    constexpr auto budget = kP2225ActorDataBodyBudget;
    expectProjected(15, paddedDrop(changed, budget - 1), paddedDrop(projected, budget));
    expectRejected(15, paddedDrop(changed, budget));
    expectRejected(15, paddedDrop(0, budget + 1));
}

} // namespace magicstar::tests
