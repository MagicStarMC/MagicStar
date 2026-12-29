#include "MagicStar/PacketAdapters/P2193/P2193ResourcePacks.h"
#include "MagicStar/PacketAdapters/P2259/P2259TerrainData.h"
#include "MagicStar/PacketAdapters/P944/P944Registry.h"
#include "MagicStar/PacketAdapters/P944/P944ChunkDelivery.h"
#include "MagicStar/Translation/Actors.h"
#include "MagicStar/Translation/Bootstrap.h"
#include "MagicStar/Translation/StackResponse.h"
#include "MagicStar/Translation/Controls.h"
#include "MagicStar/Translation/Display.h"
#include "MagicStar/Translation/ResourcePacks.h"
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
    require(ready.needsCommit(143) && ready.packet.action == Action::Pass && session.receive(input) == Action::Malformed,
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
    require(first.needsCommit(162), "embedded registry changes the session");
    session.sent(162, first);
    require(session.prepare({162, registry()}).packet.action == Action::Malformed, "duplicate registry rejected");
}

void checkPackOrder() {
    using Send = packet_adapters::P2193ServerSend;
    using Reply = packet_adapters::P2193ClientAction;
    const auto done = "\3\31resourcepackstackfinished"s;
    const auto downloaded = "\2\23downloadingfinished"s;
    for (bool required : {false, true}) {
        for (bool challenge : {false, true}) {
            packet_adapters::P2193ResourceExchange exchange;
            std::string offer(22, 0);
            offer.front() = static_cast<char>(required);
            require(!exchange.acceptServerSend(Send::Info, offer) && exchange.receive(8, done) == Reply::Reject,
                    "resource completion cannot authorize a login");
            if (challenge) {
                require(exchange.acceptServerSend(Send::Challenge, {}) &&
                        !exchange.acceptServerSend(Send::LoginSuccess, {}) &&
                        exchange.receive(4, "extra") == Reply::Reject && exchange.receive(4, {}) == Reply::Forward &&
                        exchange.receive(4, {}) == Reply::Reject, "native challenge is acknowledged only once");
            }
            require(exchange.acceptServerSend(Send::LoginSuccess, {}) &&
                    !exchange.acceptServerSend(Send::LoginSuccess, {}) &&
                    exchange.receive(129 | 0x400, "\1") == Reply::Reject &&
                    exchange.receive(129, "\2") == Reply::Reject &&
                    exchange.receive(129, "\1") == Reply::ForwardWithoutCache &&
                    exchange.receive(129, "\1") == Reply::Reject, "cache negotiation belongs to the primary client");
            require(!exchange.acceptServerSend(Send::Info, offer.substr(1)) &&
                    exchange.acceptServerSend(Send::Info, offer) && exchange.receive(8 | 0x400, done) == Reply::Reject &&
                    exchange.receive(8, done.substr(1)) == Reply::Reject, "reject incomplete or foreign pack replies");
            if (required) {
                require(exchange.receive(8, done) == Reply::Reject &&
                        exchange.receive(8, downloaded) == Reply::Forward &&
                        exchange.receive(8, done) == Reply::Reject &&
                        exchange.acceptServerSend(Send::Stack, std::string(9, 0)),
                        "required stack waits for the genuine server offer");
            }
            require(exchange.receive(8, done) == Reply::Forward && exchange.stackConfirmed() &&
                    !exchange.resourcesOpen() && exchange.receive(8, done) == Reply::Reject,
                    "optional empty offer can complete directly, never twice");
        }
    }
}

void checkPackRoutes() {
    const auto stack = hex("0000012a000000000000");
    const auto classicStack = hex("000000012a000000000000");
    const auto info = [](int protocol) {
        if (protocol <= 712) return std::string(9, 0);
        if (protocol == 729) return std::string(6, 0);
        if (protocol == 748) return std::string(5, 0);
        return std::string(protocol < 818 ? 19 : 20, 0) + "\5"s + "0.0.0" + std::string(protocol <= 1001 ? 2 : 1, 0);
    };
    const std::pair<std::string, std::string> replies[] = {
        {hex("010000"), "\0\6cancel"s},
        {hex("02020001610162"), "\1\13downloading\2\1a\1b"s},
        {hex("030000"), "\2\23downloadingfinished"s},
        {hex("040000"), "\3\31resourcepackstackfinished"s},
    };
    const auto check = [&](Route route) {
        auto session = Session::afterLogin(route, {}, fixtureDigest, {});
        const auto offer = info(route.host);
        auto sent = session->prepare({6, offer});
        require(sent.packet.action == Action::Replace && sent.packet.bytes == Frame::encode(6, info(route.client)),
                "empty offer must use recipient count, flags and world fields");
        session->sent(6, sent);
        auto answer = session->prepare({7, stack});
        if (route.client < 898)
            require(answer.packet.bytes == Frame::encode(7, classicStack), "pre-898 behavior stack");
        else
            require(answer.packet.action == Action::Pass, "preserve modern resource pack stack");
        require(session->prepare({6, std::string_view(offer).substr(1)}).packet.action == Action::Malformed &&
                session->prepare({7, stack + "\0"s}).packet.action == Action::Malformed,
                "no partial resource publication");
        for (const auto& [classic, modern] : replies) {
            const auto input = Frame::encode(8, route.client <= 1001 ? classic : modern);
            const auto expected = Frame::encode(8, route.host <= 1001 ? classic : modern);
            auto frame = input;
            auto action = packResponse(route, frame);
            require((action == Action::Replace || action == Action::Pass) && frame == expected,
                    "resource pack response retains status and identifiers");
            for (std::size_t length = 0; length < input.size(); ++length) {
                auto truncated = input.substr(0, length);
                require(packResponse(route, truncated) == Action::Malformed && truncated == input.substr(0, length),
                        "truncated response cannot be forwarded or partially translated");
            }
            auto trailing = input + "\0"s;
            require(packResponse(route, trailing) == Action::Malformed, "trailing resource pack response");
        }
    };
    for (int host : hosts) {
        for (int client : packet_adapters::kP121SupportedProtocols) check({host, client});
        for (int client : clients26) check({host, client});
    }
}

void checkBundleTextures() {
    const auto make = [](std::initializer_list<std::string_view> textures) {
        codecs::StartGameWriter w;
        for (auto name : {"", "components", "item_properties", "minecraft:icon", "textures"}) {
            w.byte(10);
            w.string(name);
        }
        for (auto texture : textures) {
            w.byte(8);
            w.string(texture);
            w.string("example");
        }
        w.bytes.append(5, '\0');
        return w.bytes;
    };
    const auto current = make({"default", "bundle_open_front", "bundle_open_back"});
    const auto classic = make({"default"});
    for (const auto protocol : {776, 786, 800}) {
        std::string out;
        require(codecs::ConvertP944ItemComponents("minecraft:blue_bundle", current, out, protocol) &&
                out == (protocol < 800 ? classic : current), "bundle texture schema boundary");
    }
    std::string out;
    require(!codecs::ConvertP944ItemComponents("minecraft:bundle", make({"bundle_open_back"}), out, 786),
            "incomplete bundle texture data rejected");
}

void checkLegacyComponents() {
    codecs::StartGameWriter blocks;
    blocks.varUInt32(1);
    blocks.string("minecraft:stone");
    blocks.bytes.append("\x0a\0\0", 3);
    const auto catalog = [](std::string_view extra) {
        codecs::StartGameWriter out;
        for (const auto v : {685, 712, 729, 748, 766}) {
            out.varUInt32(v);
            out.varUInt32(2);
            for (auto name : {std::string_view{"minecraft:leather"}, extra}) {
                out.string(name);
                out.bytes.append("\x0a\0\0", 3);
            }
        }
        return out.bytes;
    };
    const auto encoded = catalog("minecraft:unavailable");
    for (std::size_t n = 1; n < encoded.size(); ++n)
        require(!readDefinitions(blocks.bytes, std::string_view(encoded).substr(0, n)), "partial component set");
    require(!readDefinitions(blocks.bytes, encoded + '\0') &&
            !readDefinitions(blocks.bytes, catalog("minecraft:leather")), "trailing or duplicate component");
    const auto definitions = readDefinitions(blocks.bytes, encoded);
    require(definitions && definitions->items.size() == 5, "one 685/686 component family");
    Session world{{975, 712}, definitions, fixtureDigest};
    join(world);
    require(world.prepare({11, world975()}).packet.action == Action::Omit &&
            world.prepare({165, "property"}).packet.action == Action::Omit, "hold until registry");
    auto first = world.prepare({162, registry()});
    const auto expected = hex("01116d696e6563726166743a6c6561746865720a000a0a636f6d706f6e656e747300"
                              "030269648c0608046e616d65116d696e6563726166743a6c65617468657200");
    require(first.packet.action == Action::Replace && first.before.size() == 2 &&
            Frame::primary(first.before.front())->id == 11 && first.before.back() == Frame::encode(165, "property") &&
            first.packet.bytes == Frame::encode(162, expected), "old component IDs come from the embedded table");
    require(first.items && first.items->announcedId("minecraft:chain") == 639 &&
            first.items->announcedId("minecraft:item.acacia_door") == 196 &&
            !first.items->SourceId(639) && !first.items->SourceId(196) &&
            !first.items->ContainsName("minecraft:chain"), "client-only declarations cannot authorize a transaction");
    world.sent(162, first);
    require(world.prepare({162, registry()}).packet.action == Action::Malformed, "no repeated component publication");
    const auto early = ItemTable::prepare({975, 686}, registry(), fixtureDigest);
    require(early.binding && !legacyComponents(*definitions, *early.binding).empty(), "686 reuses 685 components");
    const auto later = ItemTable::prepare({975, 776}, registry(), fixtureDigest);
    require(later.binding && legacyComponents(*definitions, *later.binding).empty() &&
            later.binding->announcedId("minecraft:chain") == 656 && !later.binding->SourceId(656) &&
            later.binding->announcedId("minecraft:item.wooden_door") == 64 && !later.binding->SourceId(64),
            "776 includes declaration-only entries in its one modern registry");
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
    require(pending.needsCommit(148) && pending.packet.action == Action::Replace &&
            pending.packet.bytes == Frame::encode(148, expected) &&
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

void checkReturningInventory() {
    Session old{{975, 712}, {}, fixtureDigest};
    join(old);
    const auto slot = hex("780000000000000000000000");
    const auto reset = hex("000000");
    require(old.prepare({50, slot}).packet.action == Action::Omit &&
            old.prepare({30, reset}).packet.action == Action::Omit, "queue reconnect updates before world");
    require(old.prepare({11, world975()}).packet.action == Action::Omit, "deferred reconnect world");
    const auto first = old.prepare({162, registry()});
    auto second = old.prepare({162, registry()});
    require(first.packet.action == Action::Replace && first.before.size() == 2 &&
            Frame::primary(first.before[0])->id == 11 && Frame::primary(first.before[1])->id == 50 &&
            Frame::primary(first.packet.bytes)->id == 30 && first.before == second.before &&
            first.packet.bytes == second.packet.bytes, "reconnect prefix must be complete, ordered and repeatable");
    old.sent(162, second);
    require(old.prepare({50, slot}).packet.bytes == first.before[1] &&
            old.prepare({30, reset}).packet.action == Action::Pass, "early inventory uses the active item codec");
    // Stock 1.21.20.03 event with its two actor IDs retained. On 2193
    // there is an additional ordinal and the interaction kind is a byte.
    const auto event = hex("fdffffff1f020101f3ffffff1f07e6010200");
    const auto expected = hex("fdffffff1f0201f3ffffff1f0ee6010200");
    require(old.prepare({65, event}).packet.bytes == Frame::encode(65, expected),
            "pre-898 interaction event has no variant ordinal and uses signed interaction type");
    require(old.prepare({65, event.substr(0, event.size()-1)}).packet.action == Action::Omit,
            "a partial event must not be sent");

    auto current = translation::Session::afterLogin({975, 2225}, std::make_shared<const Definitions>(),
                                                     fixtureDigest, {});
    require(current->prepare({50, slot}).packet.action == Action::Omit, "hold slot on external registry clients");
    auto world = current->prepare({11, world975()});
    current->sent(11, world);
    auto batch = current->prepare({162, registry()});
    require(batch.packet.action == Action::Replace && batch.before.size() == 1 &&
            Frame::primary(batch.before[0])->id == 162 && Frame::primary(batch.packet.bytes)->id == 50,
            "publish verified standalone registry before buffered slot");
    Session bounded{{975, 712}, {}, fixtureDigest};
    join(bounded);
    for (int i = 0; i < 128; ++i)
        require(bounded.prepare({50, slot}).packet.action == Action::Omit, "valid bounded inventory prefix");
    require(bounded.prepare({50, slot}).packet.action == Action::Malformed, "early inventory count cap");
    Session broken{{975, 712}, {}, fixtureDigest};
    join(broken);
    broken.prepare({50, slot.substr(0,3)});
    broken.prepare({11, world975()});
    auto invalid = broken.prepare({162, registry()});
    require(invalid.packet.action == Action::Malformed && invalid.before.empty() && !invalid.items,
            "one malformed entry must withhold the entire reconnect publication");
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

void checkOlderHosts() {
    codecs::StartGameSnapshot world;
    world.entity_runtime_id = 1;
    world.base_game_version = "*";
    world.game_version = "1.21.132";
    world.hashes = true;
    world.player_property_nbt = "\x0a\0\0"s;
    codecs::StartGameWriter original, expected;
    codecs::WriteStartGameWorld(original, world, {{}, 0x7685a5e8719968a1ULL, false}, 898, {});
    codecs::WriteStartGameWorld(expected, world, {{}, 0, false}, 944, {});
    expected.boolean(false);
    codecs::WriteStartGameIds(expected, world);
    AnnouncedPlayer player{};
    require(startGame({898, 944}, original.bytes, {}, {}, player).bytes == Frame::encode(11, expected.bytes),
            "898 vanilla experimental flag must not shift the 944 world fields");

    const auto legacyBlock = hex("00c4ffffff0f00010000");
    const auto modernBlock = hex("007700010000");
    std::string update;
    auto sameBlock = [](std::uint32_t id) { return std::optional{id}; };
    require(codecs::ConvertBlockUpdate<codecs::P1001ChunkTarget>(21, legacyBlock, update, sameBlock, 898) ==
                packet_adapters::P2225ChunkConversionStatus::Converted && update == modernBlock,
            "898 negative block height must be encoded as signed on 944+");
    require(codecs::ConvertBlockUpdate<codecs::P924ChunkTarget>(21, legacyBlock, update, sameBlock, 898) ==
                packet_adapters::P2225ChunkConversionStatus::Converted && update == legacyBlock,
            "legacy block height must be preserved");
    const auto unset898 = hex("00ffffffff0f8080808008ffffffff0f06ffffffff0f8080808008ffffffff0f");
    const auto unset944 = hex("00ffffffff0fffffffff0fffffffff0f06ffffffff0fffffffff0fffffffff0f");
    require(bootstrap({898, 944}, {43, unset898}, nullptr).bytes == Frame::encode(43, unset944),
            "898 spawn uses unsigned Y");
    require(bootstrap({944, 898}, {43, unset944}, nullptr).bytes == Frame::encode(43, unset898),
            "944 spawn uses signed Y");
    require(bootstrap({898, 712}, {43, unset898}, nullptr).action == Action::Pass,
            "legacy spawn must not be converted twice");
    require(bootstrap({898, 944}, {43, unset898.substr(0, 10)}, nullptr).action == Action::Malformed,
            "truncated legacy position");
    for (int host : {898, 944}) {
        require(Route{host, 712}.known() && Route{host, 2259}.known(), "older host route");
        const auto stack = hex("010005020c0001050505020000003b000100000108000000");
        std::string converted;
        require(TranslateStackResponse(host, 975, stack, converted) ==
                    packet_adapters::P2225InventoryConversionStatus::Converted && converted == stack,
                "classic stack response must preserve request and slot IDs");
    }
}

void checkInitialization() {
    AnnouncedPlayer player{};
    const auto bad = world975(123);
    require(startGame({975, 712}, bad, {}, {}, player).action == Action::Unsupported && player.runtime == 0,
            "unsupported world cannot bind player");
    require(startGame({975, 2225}, world975().substr(0, 10), {}, {}, player).action == Action::Malformed,
            "truncated start game");
    Session session{{975, 2225}, std::make_shared<const Definitions>(), fixtureDigest};
    join(session);
    auto world = session.prepare({11, world975()});
    require(world.packet.action == Action::Replace &&
            session.prepare({162, registry()}).packet.action == Action::Malformed, "do not publish ahead of world");
    session.sent(11, world);
    auto prediction = Frame::encode(322, std::string(49, '\0') + hex("810101"));
    require(session.receive(prediction) == Action::Omit, "ignore predictions before the item registry");
    auto table = session.prepare({162, registry()});
    require(table.packet.action == Action::Replace && Frame::primary(table.packet.bytes)->id == 162,
            "separate registry on new client");
    session.sent(162, table);
    require(session.receive(prediction) == Action::Pass, "admit matching predictions in play");
    prediction.pop_back();
    require(session.receive(prediction) == Action::Omit, "reject incomplete movement predictions");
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

void checkPredictionSync() {
    const auto base = hex("8001") + std::string(36, '\0');
    const auto defaults = hex("0000803f000000000000803f");
    const auto actor = hex("8101"); // Predicted vehicle, not the primary player.
    const auto classic = base + actor + '\1';
    const auto modern = base + hex("0000803f0000003f00004040") + actor + '\1';
    const auto control = [](Route route, std::string_view body) {
        return playerControl(route, {322, body}, 7);
    };
    for (int host : {898, 944}) {
        for (int client : {975, 1001, 2168, 2193, 2225, 2259}) {
            const Route route{host, client};
            require(control(route, modern).bytes == Frame::encode(322, classic),
                    "strip the three new attributes before an old BDS reads the actor ID");
            for (std::size_t n = 0; n < modern.size(); ++n)
                require(control(route, std::string_view(modern).substr(0, n)).action == Action::Omit,
                        "truncated modern prediction");
            auto nan = modern;
            nan.replace(base.size(), 4, hex("0000c07f"));
            require(control(route, nan).action == Action::Omit &&
                    control(route, modern + '\0').action == Action::Omit &&
                    control(route, std::string(18, '\x80') + '\2' + modern.substr(2)).action == Action::Omit,
                    "reject invalid attributes or flags unknown to the older host");
        }
        require(control({host, 776}, base + actor).bytes == Frame::encode(322, base + actor + '\0') &&
                control({host, 898}, classic).action == Action::Pass &&
                control({host, 766}, classic).action == Action::Omit, "legacy prediction fields and version bounds");
    }
    for (int host : {975, 1001, 2168, 2193, 2225}) {
        require(control({host, 776}, base + actor).bytes == Frame::encode(322, base + defaults + actor + '\0') &&
                control({host, 944}, classic).bytes == Frame::encode(322, base + defaults + actor + '\1') &&
                control({host, 2259}, modern).action == Action::Pass, "restore native prediction defaults");
    }
    const auto high = std::string(18, '\x80') + '\x10' + modern.substr(2);
    require(control({975, 2259}, high).action == Action::Omit &&
            control({2225, 1001}, high).action == Action::Omit &&
            control({2168, 2259}, high).action == Action::Pass &&
            playerControl({944, 2259}, {322, modern}, 0).action == Action::Omit,
            "prediction flag widths must fit both endpoints and the player must be bound");
}

void checkControls() {
    // A distant player entering and leaving view on 26.10. Only the
    // texture and client position authority fields are present.
    const auto point = std::string(16, 'h') + hex("14000000000001050000000001000003");
    const auto modernPoint = std::string(16, 'h') + hex("2c0000000000011d") +
        "textures/ui/locator_bar_dot_3" + hex("01cdcc4c3ecdcc4c3e0001000003");
    const auto removal = std::string(16, 'r') + hex("0000000000000000000002");
    const auto legacyList = '\2' + point + removal;
    const auto modernList = '\2' + modernPoint + std::string(16, 'r') + hex("000000000000000000000002");
    require(notification({944, 2259}, {341, legacyList}).bytes == Frame::encode(341, modernList) &&
            notification({975, 944}, {341, modernList}).bytes == Frame::encode(341, legacyList),
            "locator bar must translate icon, size and removal in both directions");
    for (std::size_t n = 0; n < legacyList.size(); ++n)
        require(notification({944, 2259}, {341, std::string_view(legacyList).substr(0, n)}).action == Action::Omit,
                "partial 944 waypoint must not reach a newer client");
    require(notification({944, 712}, {341, legacyList}).action == Action::Omit, "no legacy locator bar");
    const auto middle = '\1' + std::string(16, 'h') + hex("040000000000010400000000000003");
    const auto smaller = '\1' + std::string(16, 'h') + hex("0c0000000000011d") +
        "textures/ui/locator_bar_dot_2" + hex("019a99193f9a99193f00000003");
    require(notification({944, 975}, {341, middle}).bytes == Frame::encode(341, smaller),
            "native locator mid-distance size");
    require(notification({944, 975}, {341, middle + 'x'}).action == Action::Omit,
            "locator trailing bytes");
    Session early{{975, 685}, {}, fixtureDigest};
    require(early.prepare({5, hex("000001780179")}).packet.bytes == Frame::encode(5, hex("00000179")),
            "old client disconnect must receive the filtered alternative");
    join(early);
    auto disconnect = Frame::encode(5, hex("00000178"));
    require(early.receive(disconnect) == Action::Replace && disconnect == Frame::encode(5, hex("0000017800")),
            "old client visible disconnect to modern server");
    const auto modern = hex("000101014103686921000000");
    const auto legacy = hex("0100014103686921000000");
    const auto authored898 = hex("000104") + "chat" + hex("07") + "whisper" +
        hex("0c") + "announcement" + modern.substr(2);
    for (int host : hosts) {
        const Route route{host, 712};
        const auto& authored = host == 898 ? authored898 : modern;
        require(playerControl(route, {9, legacy}, 1).bytes == Frame::encode(9, authored) &&
                notification(route, {9, authored}).bytes == Frame::encode(9, legacy), "authored plain text round trip");
        require(playerControl(route, {9, hex("06000161000000")}, 1).action == Action::Omit,
                "clients cannot author server notices");
        require(playerControl(route, {33, hex("0601")}, 1).bytes == Frame::encode(33, hex("060100")) &&
                playerControl(route, {33, hex("0602")}, 1).action == Action::Omit, "own inventory only");
        require(playerControl(route, {113, hex("01")}, 1).action == Action::Pass &&
                playerControl(route, {113, hex("02")}, 1).action == Action::Omit, "player initialization identity");
        require(!knownRequest(route, 1023) && knownRequest(route, 175) && knownRequest(route, 147),
                "unknown requests must not be forwarded");
    }
    const auto hostPos = hex("0002000000");
    const auto notice = notification({975, 2259}, {9, hostPos});
    require(notice.action == Action::Omit || notice.action == Action::Malformed, "reject empty message");
    const auto translation = hex("000202016100000000");
    const auto translation898 = hex("000209") + "translate" + hex("05") + "popup" +
        hex("0c") + "jukeboxpopup" + translation.substr(2);
    const auto notice898 = hex("000003") + "raw" + hex("03") + "tip" + hex("0d") +
        "systemmessage" + hex("11") + "textobjectwhisper" + hex("16") +
        "textobjectannouncement" + hex("0a") + "textobject" + hex("0a027b7d000000");
    require(notification({898, 2259}, {9, notice898}).bytes == Frame::encode(9, hex("00000a027b7d000000")),
            "native 1.21.132 sends lowercase object message names");
    require(notification({898, 2259}, {9, translation898}).bytes == Frame::encode(9, hex("00020201610000000000")) &&
            notification({898, 975}, {9, translation898}).bytes == Frame::encode(9, translation) &&
            notification({898, 712}, {9, authored898}).bytes == Frame::encode(9, legacy) &&
            playerControl({898, 2259}, {9, modern}, 1).bytes == Frame::encode(9, authored898) &&
            playerControl({898, 712}, {9, legacy}, 1).bytes == Frame::encode(9, authored898) &&
            playerControl({898, 2259}, {9, translation}, 1).action == Action::Omit,
            "898 text name tables belong on the 898 side only");
    auto broken898 = translation898;
    broken898[3] = '!';
    require(notification({898, 2259}, {9, broken898}).action == Action::Malformed,
            "invalid 898 category table must be rejected");
    require(notification({975, 2259}, {9, translation}).bytes == Frame::encode(9, hex("00020201610000000000")),
            "2259 translation queue flag");
    const auto hide = hex("0100000007");
    const auto typed = hex("070102");
    require(notification({975, 2225}, {326, hide}).bytes == Frame::encode(326, typed) &&
            notification({2193, 818}, {326, typed}).bytes == Frame::encode(326, hide) &&
            notification({2193, 2168}, {326, typed}).bytes == Frame::encode(326, hex("070100")) &&
            notification({2193, 712}, {326, typed}).action == Action::Omit,
            "location packet variants and unrepresentable target");
    const auto title = hex("02017400000000000174");
    require(notification({2193, 685}, {88, title}).bytes == Frame::encode(88, hex("0201740000000000")),
            "no extra filtered title before 712");
    const auto normal = "\1"s + std::string(24, 0) + hex("00010001");
    const auto moved = notification({975, 2225}, {19, normal});
    require(moved.action == Action::Replace && playerControl({975, 2225}, *Frame::primary(moved.bytes), 1).bytes ==
            Frame::encode(19, normal), "MovePlayer presence must follow the destination layout");
    const auto dimension = "\2"s + std::string(13, 0);
    require(notification({2168, 686}, {61, dimension + hex("0102000000")}).bytes == Frame::encode(61, dimension),
            "pre-712 change dimension lacks loading screen id");
}

void checkDisplay() {
    const auto classic = hex("00010e047465737405000000030141");
    const auto remove = hex("01010e047465737400000000");
    const auto change = "\3\20changefakeplayer\16\4test\5\0\0\0\1A"s;
    const auto erase = "\0\6remove\16\1\4test"s;
    const auto mixed = "\3"s + change + erase + change;
    std::vector<std::string> before;
    require(scoreboard({975, 2225}, {108, classic}, before).bytes == Frame::encode(108, "\1"s + change) &&
            scoreboard({1001, 2168}, {108, remove}, before).bytes == Frame::encode(108, "\1"s + erase),
            "project classic fake player and score removal");
    auto split = scoreboard({2168, 712}, {108, mixed}, before);
    require(before == std::vector{Frame::encode(108, classic), Frame::encode(108, remove)} &&
            split.bytes == Frame::encode(108, classic), "score changes remain in order");
    before.clear();
    for (std::size_t i = 0; i < mixed.size(); ++i) {
        require(scoreboard({2193, 975}, {108, std::string_view(mixed).substr(0, i)}, before).action == Action::Malformed
                && before.empty(), "no partial score batch on truncation");
    }
    for (const auto& registration : {hex("00010e54"), hex("01010e")}) {
        auto modern = scoreboard({975, 2259}, {112, registration}, before);
        require(modern.action == Action::Replace &&
                scoreboard({2225, 685}, *Frame::primary(modern.bytes), before).bytes == Frame::encode(112, registration),
                "score identity must round trip");
    }
    require(mapUpdate({975, 2193}, hex("02000000000000")).bytes ==
            Frame::encode(67, std::string(1, 2) + std::string(14, 0)), "empty map optionals");
    const auto map = hex("0202000000000000020200000181828408");
    const auto updated = mapUpdate({975, 2193}, map);
    require(updated.action == Action::Replace &&
            mapUpdate({2193, 975}, Frame::primary(updated.bytes)->body).bytes == Frame::encode(67, map),
            "map texture rectangle and channel order");
    const auto tracked = hex("0204000000000000010100000002770200");
    const auto modernMap = mapUpdate({1001, 2225}, tracked);
    require(modernMap.action == Action::Replace &&
            mapUpdate({2225, 712}, Frame::primary(modernMap.bytes)->body).bytes == mapUpdate({975, 712}, tracked).bytes,
            "shared tracked negative map Y");
    for (std::size_t i = 0; i < tracked.size(); ++i)
        require(mapUpdate({975, 2225}, std::string_view(tracked).substr(0, i)).action == Action::Malformed,
                "truncated map cannot publish");
    const auto title = hex("020501410142");
    const auto modernTitle = hex("020501410142000000000000");
    require(bossNotice({975, 712}, title).bytes == Frame::encode(74, hex("02050142")) &&
            bossNotice({975, 2193}, title).bytes == Frame::encode(74, modernTitle) &&
            bossNotice({2193, 975}, modernTitle).bytes == Frame::encode(74, title),
            "filtered title and fixed boss record");
    const auto request = hex("020154");
    const auto fixed = hex("0254010000000000000000");
    const auto implicit = hex("02010000000000000000");
    require(bossRequest({2193, 712}, request, 42).bytes == Frame::encode(74, implicit) &&
            bossRequest({975, 2225}, implicit, 42).bytes == Frame::encode(74, request) &&
            bossRequest({2168, 712}, request, 42).bytes == Frame::encode(74, fixed) &&
            bossRequest({975, 2168}, fixed, 43).action == Action::Omit &&
            bossRequest({2193, 712}, request, 43).action == Action::Omit,
            "boss requests use the server-announced player");
    require(notification({2193, 712}, {38, hex("02040f")}).bytes == Frame::encode(38, hex("02041e")) &&
            notification({975, 2225}, {38, hex("02041e")}).bytes == Frame::encode(38, hex("02040f")),
            "hurt armour mask changes signedness");
    require(notification({2193, 776}, {308, hex("02021402")}).bytes == Frame::encode(308, hex("02010a01")),
            "legacy HUD byte elements");
}

void checkMovementCorrection() {
    // A 26.51 server correcting a player's position during a dimension change.
    const auto player = hex("000000003f723d95420000003f000000002e90a0bd00000000000000000000000000015b");
    const auto legacy = hex("000000003f723d95420000003f000000002e90a0bd00000000015b");
    for (int host : hosts) {
        for (int client : {685, 686, 712, 729, 748, 766, 776, 786, 800, 818, 819}) {
            require(notification({host, client}, {161, player}).bytes == Frame::encode(161, legacy),
                    "player correction must omit the entire vehicle suffix before 827");
        }
        require(notification({host, 827}, {161, player}).action == Action::Pass, "827 includes rotation");
    }
    Session session{{2193, 712}, {}, fixtureDigest};
    join(session);
    require(session.prepare({161, player}).packet.bytes == Frame::encode(161, legacy), "session routes correction");
    auto vehicle = player;
    vehicle[0] = 1;
    const auto oldVehicle = vehicle.substr(0, 33) + vehicle.substr(34);
    require(notification({2193, 686}, {161, vehicle}).bytes == Frame::encode(161, oldVehicle) &&
            notification({2193, 712}, {161, vehicle}).action == Action::Pass, "vehicle rotation is retained");
    vehicle.replace(33, 1, hex("010000803f"));
    require(notification({2193, 685}, {161, vehicle}).action == Action::Unsupported &&
            notification({2193, 712}, {161, vehicle}).action == Action::Pass, "no silent loss of angular velocity");
    for (std::size_t n = 0; n < vehicle.size(); ++n) {
        require(notification({2193, 712}, {161, std::string_view(vehicle).substr(0, n)}).action == Action::Malformed,
                "truncated correction");
    }
    require(notification({975, 712}, {161, player + "\0"s}).action == Action::Malformed, "trailing correction");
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
    // Cross the one- and two-byte payload length limits on the same cached storage.
    for (const auto& suffix : {""s, "player one"s, "other private suffix"s, std::string(127 - layer.bytes.size(), 'a'),
                               std::string(128 - layer.bytes.size(), 'b'), std::string(16384, '\0')}) {
        codecs::StartGameWriter section;
        section.bytes = hex("00000000000100000000000001");
        section.string(layer.bytes + suffix);
        section.bytes.append(2, '\0');
        const auto packet = terrain(toModern, {174, section.bytes}, forward, &cache);
        require(packet.action == Action::Replace, "classic subchunk with nonempty v9 storage");
        require(terrain(toModern, {174, section.bytes}, forward, nullptr).bytes == packet.bytes,
                "uncached storage must retain the same private suffix");
        const auto roundTrip = terrain(toClassic, *Frame::primary(packet.bytes), reverse, &cache);
        require(roundTrip.bytes == Frame::encode(174, section.bytes), "subchunk cache must not share private suffixes");
        section.bytes[3] = 2;
        require(terrain(toModern, {174, section.bytes}, forward, &cache).action == Action::Malformed,
                "subchunk absolute y must match center and offset");
    }
    const auto flat975 = hex("000000feffffff0f00000003") + "abc"s;
    const auto flat1001 = hex("000000feffffff0f01000003") + "abc"s;
    const auto flat2259 = hex("000000000102000003") + "abc\0"s;
    require(terrain({975, 2259}, {58, flat975}, BlockMap{{975, 2259}}, &cache).bytes == Frame::encode(58, flat2259),
            "a flat 975 world must request one subchunk on 2259");
    require(terrain({975, 1001}, {58, flat975}, BlockMap{{975, 1001}}, nullptr).bytes == Frame::encode(58, flat1001),
            "1001 carries a count in its fixed-width limit");
    require(terrain({1001, 2259}, {58, flat1001}, BlockMap{{1001, 2259}}, nullptr).bytes == Frame::encode(58, flat2259),
            "1001 subchunk count must not be incremented again");
    require(terrain({975, 712}, {58, flat975}, BlockMap{{975, 712}}, nullptr).action == Action::Pass,
            "keep legacy highest-index semantics");
    const auto column = hex("000000000003") + "abc"s;
    require(terrain({975, 712}, {58, column}, BlockMap{{975, 712}}, &cache).action == Action::Pass,
            "request-only columns pass when the envelope is already correct");
    const auto projected = terrain(toModern, {58, column}, forward, &cache);
    require(projected.bytes == Frame::encode(58, hex("0000000000000003") + "abc\0"s) &&
            !Publication{projected}.needsCommit(58), "column envelope and trailer must match the target");
    require(terrain(toClassic, *Frame::primary(projected.bytes), reverse, &cache).bytes == Frame::encode(58, column),
            "modern column round trip retains opaque payload");
    require(terrain(toModern, {58, column + "x"}, forward, &cache).action == Action::Malformed,
            "no fast path for trailing bytes");
    auto delta = actorDelta({975, 2225}, hex("0160fc2a"));
    require(delta.action == Action::Replace &&
            actorDelta({2225, 975}, Frame::primary(delta.bytes)->body).bytes == Frame::encode(111, hex("0160fc2a")),
            "reserved actor delta flags on 975");
    const auto motion = Frame::primary(delta.bytes)->body;
    for (int client : {685, 712, 860, 898, 924, 944}) {
        require(actorDelta({2225, client}, motion).bytes == Frame::encode(111, hex("0160fe2a")),
                "pre-975 BDS sets all seven reserved actor delta bits");
    }
    require(actorDelta({975, 712}, hex("0160fc2a")).bytes == Frame::encode(111, hex("0160fe2a")),
            "compressed host and client use different completion masks");
    auto completion = actorDelta({975, 2225}, hex("0160fe2a"));
    require(completion.action == Action::Replace && completion.bytes != delta.bytes &&
            actorDelta({2225, 1001}, Frame::primary(completion.bytes)->body).bytes ==
                Frame::encode(111, hex("0160fe2a")), "975 completion must survive modern encoding");
}

} // namespace

void runMultiBackendTests() {
    checkOlderHosts();
    checkInitialization();
    checkPackRoutes();
    checkPackOrder();
    checkBundleTextures();
    checkLegacyComponents();
    checkSession();
    checkReturningInventory();
    checkWindowAndCatalog();
    checkPredictionSync();
    checkControls();
    checkDisplay();
    checkMovementCorrection();
    checkTerrain();
}
} // namespace magicstar::tests
