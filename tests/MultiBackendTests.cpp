#include "MagicStar/PacketAdapters/P2259/P2259TerrainData.h"
#include "MagicStar/Translation/Actors.h"
#include "MagicStar/Translation/Session.h"
#include "MagicStar/Translation/StackRequest.h"

#include <stdexcept>

namespace magicstar::tests {
namespace {
using namespace translation;
using namespace std::string_literals;
namespace codecs = packet_adapters::detail;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string hex(std::string_view input) {
    constexpr std::string_view digits = "0123456789abcdef";
    std::string bytes;
    while (input.size() >= 2) {
        const auto upper = digits.find(input[0]);
        const auto lower = digits.find(input[1]);
        require(upper < 16 && lower < 16, "invalid fixture");
        bytes.push_back(static_cast<char>((upper << 4) | lower));
        input.remove_prefix(2);
    }
    require(input.empty(), "odd fixture");
    return bytes;
}

std::string login(int protocol) {
    std::string bytes("\1\0\0", 3);
    bytes.push_back(static_cast<char>(protocol >> 8));
    bytes.push_back(static_cast<char>(protocol));
    bytes.append("\x0a\x01\0\0\0x\x01\0\0\0y", 11);
    return bytes;
}

std::string world975(std::uint64_t checksum = 12362825084937591915ULL) {
    codecs::StartGameSnapshot world;
    world.entity_runtime_id = 1;
    world.base_game_version = "*";
    world.game_version = "1.26.20";
    world.hashes = true;
    world.player_property_nbt = "\x0a\0\0"s;
    codecs::StartGameWriter out;
    codecs::WriteStartGameWorld(out, world, {{}, checksum, false}, 975, {});
    out.boolean(false);
    codecs::WriteStartGameIds(out, world);
    return out.bytes;
}

std::string registry() {
    codecs::StartGameWriter out;
    out.varUInt32(1);
    out.string("minecraft:leather");
    out.little16(413);
    out.boolean(false);
    out.varSigned32(2);
    out.bytes.append("\x0a\0\0", 3);
    return out.bytes;
}

// Isolate the per-connection state machine from the full stock registry fixture.
std::optional<std::string> fixtureDigest(std::string_view bytes) {
    if (bytes != registry()) return {};
    return "1b1841567418cd87756fdd77a5a3dc558638263fa9902d1c51c137606d3a015a";
}

void join(Session& session) {
    auto input = login(session.route.client);
    const auto settings = std::string(10, 0);
    auto ready = session.prepare({143, settings});
    require(ready.packet.action == Action::Pass && session.receive(input) == Action::Malformed,
            "login must wait for successful settings delivery");
    session.sent(143, ready);
    require(session.receive(input) == Action::Replace && input == login(session.route.host),
            "only replace the negotiated protocol prefix");
    require(session.receive(input) == Action::Malformed, "second login cannot replace a live identity");
}

void enter712(Session& session) {
    join(session);
    require(session.prepare({11, world975()}).packet.action == Action::Omit, "712 waits for embedded registry");
    require(session.prepare({165, "a"}).packet.action == Action::Omit &&
            session.prepare({165, "b"}).packet.action == Action::Omit, "defer actor properties");
    auto first = session.prepare({162, registry()});
    require(first.packet.action == Action::Replace && first.before.size() == 2 &&
            Frame::primary(first.before.front())->id == 11 && first.before.back() == Frame::encode(165, "a") &&
            first.packet.bytes == Frame::encode(165, "b"), "publish world, then properties in wire order");
    auto request = Frame::encode(147, hex("01050100010c0000000005023b00000000000000ffffffff"));
    require(session.receive(request) == Action::Malformed, "unpublished table cannot enable inventory");
    session.sent(162, first);
    require(session.prepare({162, registry()}).packet.action == Action::Malformed, "duplicate registry rejected");
}

void checkSession() {
    Session session{{975, 712}, {}, fixtureDigest};
    enter712(session);
    const auto source = hex("01050100010c0000000005023b00000000000000ffffffff");
    const auto target = hex("01050100010c0005023b00000000ffffffff");
    const auto response = hex("010005020c0001050505020000003b000100000104000000");
    const auto expected = hex("010005020c00000000010505050200003b0000000001000001040000");
    require(session.prepare({148, response}).packet.action == Action::Omit, "unsolicited server result");
    for (std::size_t size = 0; size < source.size(); ++size) {
        auto truncated = Frame::encode(147, std::string_view(source).substr(0, size));
        require(session.receive(truncated) == Action::Malformed, "truncated stack request");
    }
    auto request = Frame::encode(147, source);
    require(session.receive(request) == Action::Replace && request == Frame::encode(147, target),
            "712 take one from slot five into cursor on 975");
    request = Frame::encode(147, source);
    require(session.receive(request) == Action::Omit, "do not submit the request twice");
    auto pending = session.prepare({148, response});
    require(pending.packet.action == Action::Replace && pending.packet.bytes == Frame::encode(148, expected) &&
            expected.size() == 28, "two ordinary 712 containers each carry a zero dynamic id");
    require(session.prepare({148, response}).packet.action == Action::Replace, "prepare cannot retire an ack");
    session.sent(148, pending);
    request = Frame::encode(147, source);
    require(session.prepare({148, response}).packet.action == Action::Omit &&
            session.receive(request) == Action::Omit, "duplicate result or retired request");
    auto denied = Frame::encode(147, hex("0107010c020100ffffffff"));
    require(session.receive(denied) == Action::Reply && denied == Frame::encode(148, hex("010107")),
            "unpublished recipe gets a local rejection for the same request");
    require(session.fail() && !session.fail() && session.receive(request) == Action::Malformed,
            "failed session cannot be reused");
    Session reconnect{{975, 712}, {}, fixtureDigest};
    enter712(reconnect);
    require(reconnect.prepare({148, response}).packet.action == Action::Omit &&
            reconnect.receive(request) == Action::Replace, "reconnect inherits no pending or retired IDs");
}

void checkWindowAndCatalog() {
    constexpr Route route{975, 2225};
    const auto encoded = registry();
    auto table = ItemTable::prepare(route, encoded, fixtureDigest);
    require(table.binding && table.binding->size() == 1 && table.binding->TargetId(413) == 384 &&
            table.binding->SourceId(384) == 413 && !table.binding->SourceId(413) &&
            !ItemTable::prepare(route, encoded, nullptr).binding &&
            !ItemTable::prepare(route, encoded.substr(1), fixtureDigest).binding, "verified reversible item directory");
    BlockMap blocks(route);
    Window window{4, 15};
    Directory recipes{{17}, {}};
    Directory creative{{27}, {}};
    std::vector<std::uint32_t> ids;
    const StackScope scope{{*table.binding, blocks, PacketDirection::ClientToServer}, window,
                           &recipes, &creative, ids};
    auto check = [&](std::string_view input, Action action, std::string_view output) {
        ids.clear();
        const auto bytes = hex(input);
        std::string converted;
        require(StackRequest(route, bytes, scope).translate(converted) == action &&
                converted == hex(output) && ids == std::vector<std::uint32_t>{5}, "catalog or offer scope");
    };
    check("0105010a0c110100ffffffff", Action::Replace, "0105010c110100ffffffff");
    check("0105010c0e110100ffffffff", Action::Unsupported, "");
    check("0105010c0e1b0100ffffffff", Action::Replace, "0105010e1b0100ffffffff");
    check("0105010a0c210100ffffffff", Action::Unsupported, "");
    window.offers = std::make_shared<const std::vector<std::uint32_t>>(std::initializer_list<std::uint32_t>{33});
    check("0105010a0c210100ffffffff", Action::Replace, "0105010c210100ffffffff");
    window = {};
    check("0105010a0c210100ffffffff", Action::Unsupported, "");

    RequestLedger ledger;
    const std::uint32_t batch[]{5, 7}, overlap[]{9, 7}, single[]{9}, twice[]{9, 9};
    require(!ledger.submit(twice, 4) && ledger.submit(batch, 4) && !ledger.submit(overlap, 5) &&
            ledger.submit(single, 5), "request batch is atomic");
    ledger.close(4);
    require(!ledger.matches(batch) && !ledger.submit(batch, 5) && ledger.matches(single) &&
            !ledger.matches(twice), "window close must only retire its own requests");
    ledger.sent(single);
    require(!ledger.matches(single), "only one response per request");
}

void checkInitialization() {
    std::uint64_t player{};
    const auto bad = world975(123);
    require(startGame({975, 712}, bad, {}, {}, player).action == Action::Unsupported && player == 0,
            "unsupported world cannot bind player");
    require(startGame({975, 2225}, world975().substr(0, 10), {}, {}, player).action == Action::Malformed,
            "truncated start game");
    Session session{{975, 2225}, std::make_shared<const Definitions>(), fixtureDigest};
    join(session);
    auto world = session.prepare({11, world975()});
    require(world.packet.action == Action::Replace &&
            session.prepare({162, registry()}).packet.action == Action::Malformed, "do not publish ahead of world");
    session.sent(11, world);
    auto table = session.prepare({162, registry()});
    require(table.packet.action == Action::Replace && Frame::primary(table.packet.bytes)->id == 162,
            "separate registry on new client");
    session.sent(162, table);
    auto open = session.prepare({46, hex("040f00000000")});
    require(open.packet.action == Action::Pass, "open window");
    session.sent(46, open);
    auto close = Frame::encode(47, hex("030f00"));
    require(session.receive(close) == Action::Omit, "discard stale client close");
    auto take = Frame::encode(147, hex("0105010000010c0005010000003b00000000000000ffffffff"));
    require(session.receive(take) == Action::Replace, "modern client take on classic host");
    auto closing = session.prepare({47, hex("040f01")});
    const auto rejection = hex("010105");
    require(session.prepare({148, rejection}).packet.action == Action::Replace, "close still pending");
    session.sent(47, closing);
    require(session.prepare({148, rejection}).packet.action == Action::Omit, "late ack after close");
}

void checkTerrain() {
    const BlockMap copper{{2225, 2259}};
    constexpr auto jukebox = 0x5fb247a6U;
    bool testedAlias = false;
    for (const auto& row : codecs::kP2259TerrainReplacements) {
        if (row.target == jukebox) {
            testedAlias = true;
            require(copper.display(row.source) == jukebox && !copper.toClient(row.source) &&
                    copper.toHost(jukebox) == jukebox, "display alias must not replace real jukebox");
        } else {
            require(copper.toClient(row.source) == row.target && copper.toHost(row.target) == row.source,
                    "typed block substitution must round trip");
        }
    }
    require(testedAlias && !copper.known(0xffffffffU), "missing alias or accepted unknown block");
    const auto classic = Frame::encode(175, hex("000103060100000000ff01"));
    const auto modern = Frame::encode(175, hex("000100ff01fffffffffeffffff03000000"));
    auto request = classic;
    require(chunkRequest({2225, 712}, request) == Action::Replace && request == modern &&
            chunkRequest({975, 2225}, request) == Action::Replace && request == classic, "signed chunk center");
    request.pop_back();
    require(chunkRequest({2225, 712}, request) == Action::Malformed, "truncated chunk offsets");
    const Route toModern{975, 2225};
    const Route toClassic{2225, 975};
    const BlockMap forward{toModern}, reverse{toClassic};
    TranslationCache cache(64 * 1024);
    codecs::StartGameWriter layer;
    layer.bytes = hex("09010001");
    layer.varSigned32(jukebox);
    for (auto suffix : {"player one", "other private suffix"}) {
        codecs::StartGameWriter section;
        section.bytes = hex("00000000000100000000000001");
        section.string(layer.bytes + suffix);
        section.bytes.append(2, '\0');
        const auto packet = terrain(toModern, {174, section.bytes}, forward, &cache);
        require(packet.action == Action::Replace, "classic subchunk with nonempty v9 storage");
        const auto roundTrip = terrain(toClassic, *Frame::primary(packet.bytes), reverse, &cache);
        require(roundTrip.bytes == Frame::encode(174, section.bytes), "subchunk cache must not share private suffixes");
        section.bytes[3] = 2;
        require(terrain(toModern, {174, section.bytes}, forward, &cache).action == Action::Malformed,
                "subchunk absolute y must match center and offset");
    }
    auto delta = actorDelta({975, 2225}, hex("0160fc2a"));
    require(delta.action == Action::Replace &&
            actorDelta({2225, 975}, Frame::primary(delta.bytes)->body).bytes == Frame::encode(111, hex("0160fc2a")),
            "reserved actor delta flags on 975");
}

} // namespace

void runMultiBackendTests() {
    checkInitialization();
    checkSession();
    checkWindowAndCatalog();
    checkTerrain();
}
} // namespace magicstar::tests
