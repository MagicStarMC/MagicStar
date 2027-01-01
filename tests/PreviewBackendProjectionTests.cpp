#include "MagicStar/PacketAdapters/P2259/P2259Routes.h"
#include "MagicStar/PacketAdapters/P2259/P2259Terrain.h"
#include "MagicStar/PacketAdapters/Preview/PreviewBackendProjection.h"
#include "MagicStar/PacketAdapters/Preview/PreviewInventoryInput.h"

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

void check2259Routes() {
    using p2259::Ingress;
    auto output = "keep"s;
    for (const PacketId id : {4, 8, 69, 84, 115, 323, 340}) {
        require(p2259::BootstrapRequest(id) && p2259::ProjectRequest(id, {}, output) == Ingress::Original &&
                    output == "keep",
                "bootstrap requests retain the native body");
    }
    require(!p2259::BootstrapRequest(1) && !p2259::BootstrapRequest(193) &&
                p2259::ProjectRequest(1, {}, output) == Ingress::Discard &&
                p2259::ProjectRequest(193, "\0\0\x08\xd3"sv, output) == Ingress::Discard &&
                p2259::ProjectRequest(193, "\0\0\x08\xb1"sv, output) == Ingress::Discard && output == "keep",
            "login and network negotiation stay outside ordinary requests even for a matching protocol");
    const auto respawn = std::string(12, '\0') + "\2\x82\1"s;
    require(p2259::ProjectRequest(113, "\x82\1"sv, output, 130) == Ingress::Original &&
                p2259::ProjectRequest(113, "\x82\1"sv, output, 131) == Ingress::Discard &&
                p2259::ProjectRequest(113, "\x82\1\0"sv, output, 130) == Ingress::Discard &&
                p2259::ProjectRequest(45, respawn, output, 130) == Ingress::Original &&
                p2259::ProjectRequest(45, respawn, output, 131) == Ingress::Discard &&
                p2259::ProjectRequest(45, std::string(13, '\0') + "\x82\1"s, output, 130) == Ingress::Discard &&
                p2259::ProjectRequest(312, "\4\0"sv, output, 130) == Ingress::Original &&
                p2259::ProjectRequest(312, "\4\0"sv, output, 0) == Ingress::Discard &&
                p2259::ProjectRequest(312, "\4\1\0"sv, output, 130) == Ingress::Discard &&
                p2259::ProjectRequest(312, "\0\0"sv, output, 130) == Ingress::Discard && output == "keep",
            "2259 acknowledgements must match the announced player and exact request layout");
    require(!p2259::BootstrapRequest(5) &&
                p2259::ProjectRequest(5, "\x1c\1"sv, output) == Ingress::Projected && output == "\x1c\1"sv &&
                p2259::ProjectRequest(5, "\xae\2\1"sv, output) == Ingress::Discard &&
                p2259::ProjectRequest(5, "\x1c\0\0"sv, output) == Ingress::Discard && output == "\x1c\1"sv,
            "2259 disconnect must use the native reason and message projector before player binding");
    output = "keep";
    require(p2259::SharedServerPacket(2) && p2259::SharedServerPacket(351) &&
                !p2259::SharedServerPacket(77) && !p2259::SharedServerPacket(85) &&
                !p2259::SharedServerPacket(143) && !p2259::SharedServerPacket(166) &&
                !p2259::SharedServerPacket(1023),
            "only shared server packets may bypass the outbound adapter");
    require(!p2259::BootstrapRequest(47) && !p2259::BootstrapRequest(1023) &&
                p2259::ProjectRequest(47, "\1\0\0"sv, output) == Ingress::Original &&
                p2259::ProjectRequest(58, {}, output) == Ingress::Discard &&
                p2259::ProjectRequest(85, "\3srv\xbc\x4a\1\0\0"sv, output) == Ingress::Discard &&
                p2259::ProjectRequest(1023, {}, output) == Ingress::Discard && output == "keep",
            "ordinary shared requests pass through while server-only and unknown packets stay out");

    for (const PacketId id : {21, 58, 110, 136, 172, 174})
        require(!p2259::SharedServerPacket(id), "terrain and native blobs must not bypass palette projection");
    for (const PacketId id : {12, 13, 15, 25, 31, 32, 39, 49, 50, 52, 123, 145})
        require(!p2259::SharedServerPacket(id), "item and actor block hashes require palette projection");
    require(!p2259::SharedServerPacket(199), "unlocks must follow the recipient's filtered recipe directory");
    require(p2259::BootstrapRequest(129) && !p2259::BootstrapRequest(135) &&
                p2259::ProjectRequest(129, "\1"sv, output) == Ingress::Projected && output == "\0"sv &&
                p2259::ProjectRequest(129, "\2"sv, output) == Ingress::Discard &&
                p2259::ProjectRequest(129, {}, output) == Ingress::Discard &&
                p2259::ProjectRequest(135, {}, output) == Ingress::Discard && output == "\0"sv,
            "projected terrain never advertises native blob caching");
    constexpr auto chat = "\0\1\1\3Bob\2Hi\0\0\0"sv;
    constexpr auto system = "\0\0\6\1X\0\0\0"sv;
    constexpr auto whisper = "\0\1\7\3Bob\2Hi\0\0\0"sv;
    constexpr auto translated = "\1\2\2\1X\0\0\0\0\0"sv;
    require(p2259::ProjectRequest(9, chat, output) == Ingress::Original && output == "\0"sv &&
                p2259::ProjectRequest(9, system, output) == Ingress::Discard &&
                p2259::ProjectRequest(9, whisper, output) == Ingress::Discard &&
                p2259::ProjectRequest(9, translated, output) == Ingress::Discard && output == "\0"sv &&
                ProjectPacket({S2C, kToPreview, 9}, system, output) && output == system &&
                ProjectPacket({S2C, kToPreview, 9}, whisper, output) && output == whisper &&
                ProjectPacket({S2C, kToPreview, 9}, "\1\2\2\1X\0\0\0\0"sv, output) && output == translated &&
                ProjectPacket({S2C, kToPreview, 9}, chat, output) && output == chat &&
                p2259::ProjectRequest(361, chat, output) == Ingress::Discard && output == chat,
            "ordinary chat is bidirectional without interpreting managed chat as plaintext");
    const auto editor = "\0\x2a"s + std::string(10, '\0');
    require(p2259::ProjectRequest(78, editor + '\0', output) == Ingress::Projected && output == editor,
            "2259 command block updates lose only the disabled preview flag on their way to 2225");
    require(p2259::ProjectRequest(78, editor, output) == Ingress::Discard &&
                p2259::ProjectRequest(78, editor + '\1', output) == Ingress::Discard && output == editor,
            "wrong-layout and unrepresentable command block updates preserve the prior output");
}

void check2259PlayerCommands() {
    using p2259::Ingress;
    const auto field = [](std::string_view value) {
        std::string bytes;
        wire::appendVarUInt32(bytes, static_cast<std::uint32_t>(value.size()));
        bytes.append(value);
        return bytes;
    };
    const auto current = field("sameactorblockreplacementretainsitemsfix");
    const auto suffix = "0123456789abcdef"s + field("request") + "playerId\0"s;
    const auto player = field("player") + suffix;
    for (auto line : {"/help", "/sc", "/sc info", "/sc emoji", "/gamemode creative"}) {
        const auto prefix = field(line) + player;
        auto request = prefix + current;
        require(p2259::ProjectRequest(77, request, request) == Ingress::Projected &&
                    request == prefix + field("latest"),
                "2259 commands retain the exact line, origin, IDs and internal flag for BDS permission checks");
        require(p2259::ProjectRequest(77, request, request) == Ingress::Original,
                "the rewritten player request needs no second translation");
    }

    const auto prefix = field("/help") + player;
    const auto request = prefix + current;
    std::string declared;
    require(p2259::ProjectRequest(77, prefix + field("SameActorBlockReplacementRetainsItemsFix"), declared) ==
                Ingress::Projected && declared == prefix + field("latest"), "map the exact 2259 schema spelling");
    auto output = "keep"s;
    const auto rejected = [&](std::string_view body) {
        return p2259::ProjectRequest(77, body, output) == Ingress::Discard && output == "keep";
    };
    for (auto origin : {"", "Player", "devconsole", "test", "automationplayer", "dedicatedserver"})
        require(rejected(field("/help") + field(origin) + suffix + current), "reject non-player command origins");
    for (auto version : {"", "57", "Latest", "SAMEACTORBLOCKREPLACEMENTRETAINSITEMSFIX",
                         "sameactorblockreplacementretainsitemsfixx", "gametestrunsetmultitag", "unknown"})
        require(rejected(prefix + field(version)), "only the verified 2259 current name maps to latest");
    for (std::size_t n = 0; n < request.size(); ++n)
        require(rejected(std::string_view(request).substr(0, n)), "reject every incomplete 2259 request");
    auto badFlag = prefix;
    badFlag.back() = '\2';
    require(rejected(field("") + player + current) && rejected(badFlag + current) && rejected(request + '\0') &&
                rejected(prefix + "\xa8\0"s + current.substr(1)) &&
                rejected(field(std::string(1024 * 1024, 'x')) + player + current),
            "reject empty, malformed, noncanonical or excessive 2259 commands before projection");
    require(p2259::SharedServerPacket(100) &&
                p2259::ProjectRequest(101, "\1\0\1\0"sv, output) == Ingress::Original && output == "keep",
            "form requests and client cancellation responses keep their native route");
}

void check2259CommandAndMovement() {
    using p2259::Ingress;
    auto output = "keep"s;
    const auto fields = "\1x\6player"s + std::string(26, '\0');
    const auto latest = fields + "\6latest";
    require(p2259::ProjectRequest(77, latest, output) == Ingress::Original &&
                p2259::ProjectRequest(77, fields + "\7initial", output) == Ingress::Original && output == "keep",
            "the receiving server selects latest and handles known explicit command versions");
    require(p2259::ProjectRequest(77, latest + '\0', output) == Ingress::Discard &&
                p2259::ProjectRequest(77, fields + "\6lates", output) == Ingress::Discard &&
                p2259::ProjectRequest(77, fields + "\6future", output) == Ingress::Discard && output == "keep",
            "malformed latest and unverified command versions cannot pass through");

    // Eighteen seven-bit groups put actor flags 130 and 131 in bits 4 and 5 of the last group.
    const auto prefix = std::string(18, '\x80');
    const auto movement = std::string(48, '\0') + "\2\0"s;
    require(p2259::ProjectRequest(322, prefix + '\x10' + movement, output) == Ingress::Original &&
                p2259::ProjectRequest(322, prefix + '\x20' + movement, output) == Ingress::Discard &&
                p2259::ProjectRequest(322, prefix + '\x10', output) == Ingress::Discard && output == "keep",
            "movement prediction accepts the last shared actor flag and rejects extra flags or a missing body");
}

void check2259Terrain() {
    using p2259::ProjectTerrain;
    constexpr std::uint32_t scaffold = 0x94e65d0fU, bottomFalse = 0x18f0eed1U;
    constexpr std::uint32_t powered = 0x558fbcfeU, unlocked = 0xbdc7ef11U;
    constexpr std::uint32_t discPress = 0xa3104205U, jukebox = 0x5fb247a6U;
    const auto click = [](std::uint32_t hash) {
        auto use = "\0\1\2\4\6\1\0\0"s + std::string(32, '\0');
        wire::appendVarUInt32(use, hash);
        return use + "\1\1"s;
    };
    const auto embedded = [&](std::uint32_t hash) {
        return std::string(32, '\0') + "\1\104\1\0\0"s + std::string(21, '\0') + "\1\0\0\0"s +
               click(hash) + std::string(32, '\0');
    };
    for (const auto& row : packet_adapters::detail::kP2259TerrainReplacements) {
        const auto client = row.target;
        const auto native = client == jukebox ? jukebox : row.source;
        std::string converted;
        const auto header = "\0\0\2\0"s;
        require(p2259::ProjectRequest(30, header + click(client), converted) == p2259::Ingress::Projected &&
                converted == header + click(native), "2259 standalone click must restore the backend block ID");
        require(p2259::ProjectRequest(144, embedded(client), converted) == p2259::Ingress::Projected &&
                converted == embedded(native), "2259 embedded click must restore the backend block ID");
        using namespace preview_ingress;
        InventoryInputLayout layout;
        converted = header + click(client);
        require(ProjectInventoryInput(converted, InventoryPacket::Transaction, WireModel::P2259,
                                      WireModel::P2225, converted, layout) &&
                converted == header + click(native) && layout.transaction && layout.transaction->block &&
                layout.transaction->block->id == native && layout.transaction->bytes == converted.size() &&
                layout.transaction->block->offset + layout.transaction->block->length + 2 == converted.size(),
                "projected block layout must describe output after a variable-width change, including in-place");
        // A second embedded action starts immediately after the resized transaction and its presence bit.
        const auto withStack = [&](std::uint32_t hash) {
            auto input = embedded(hash);
            input.replace(32, 2, "\2\104\110"sv);
            input.replace(input.size() - 32, 1, "\1\1\1\21\23\0\0\0\0\0"sv);
            return input;
        };
        const auto expected = withStack(native);
        require(ProjectInventoryInput(withStack(client), InventoryPacket::PlayerAuthInput, WireModel::P2259,
                                      WireModel::P2225, converted, layout) &&
                converted == expected && layout.transaction && layout.transaction->block &&
                layout.transaction->block->id == native &&
                layout.transaction->offset + layout.transaction->bytes + 1 == layout.requests.request_offset &&
                layout.requests.request_offset + layout.requests.request_bytes == converted.size() - 31,
                "a following embedded stack must stay aligned after the projected ID changes width");
        auto air = header + click(client);
        air[4] = 2;
        require(p2259::ProjectRequest(30, air, converted) == p2259::Ingress::Projected &&
                converted == air, "click-air placeholder has no block identity");
    }
    {
        using namespace preview_ingress;
        // A 4-byte p2259 ID becomes a 5-byte p2225 ID. Pad one legacy slot up to the exact limit.
        const auto use = click(0x00e7420cU);
        auto full = "\0\1\1\0"s;
        const auto padding = static_cast<std::uint32_t>(kTransactionBodyBudget - use.size() - 9);
        wire::appendVarUInt32(full, padding);
        full.append(padding, '\0');
        full += "\2\0"s + use;
        InventoryInputLayout layout;
        auto converted = "keep"s;
        require(full.size() == kTransactionBodyBudget &&
                InspectInventoryInput(full, InventoryPacket::Transaction, WireModel::P2259, layout) &&
                ProjectInventoryInput(full, InventoryPacket::Transaction, WireModel::P2259, WireModel::P2225,
                                      converted, layout).disposition == BodyDisposition::CapacityExceeded &&
                converted == "keep" && layout.transaction && layout.transaction->block &&
                layout.transaction->block->id == 0x00e7420cU && layout.transaction->bytes == full.size(),
                "growing a block ID past the target budget cannot publish bytes or a partial layout");
    }
    const auto block = [](std::uint32_t id) {
        auto bytes = "\1\3\5"s;
        wire::appendVarUInt32(bytes, id);
        return bytes;
    };
    auto output = "keep"s;
    const auto update = block(scaffold) + "\3\0"s;
    require(ProjectTerrain(21, update, output) && output == block(bottomFalse) + "\3\0"s &&
                ProjectTerrain(110, block(powered) + "\3\0\5\6"s, output) && output == block(unlocked) + "\3\0\5\6"s,
            "single and synced block updates retain signed positions, flags, layers and entity fields");
    const auto layers = [&](std::uint32_t first, std::uint32_t second) {
        return "\2\4\6\1"s + block(first) + "\3\2\1\1"s + block(second) + "\1\2\3"s;
    };
    output = layers(discPress, 0x27e06abfU);
    require(ProjectTerrain(172, output, output) && output == layers(jukebox, 0xe672e56cU) &&
                ProjectTerrain(21, block(jukebox) + "\0\0"s, output) && output == block(jukebox) + "\0\0"s,
            "both subchunk update layers use the terrain palette and shared IDs stay unchanged");

    const auto storage = [](std::uint32_t id) {
        auto bytes = "\x09\1\0\1"s;
        wire::appendVarUInt32(bytes, (id << 1) ^ (0U - (id >> 31)));
        return bytes;
    };
    const auto framed = [](const std::string& payload) {
        std::string bytes;
        wire::appendVarUInt32(bytes, static_cast<std::uint32_t>(payload.size()));
        return bytes + payload;
    };
    const auto request = "\0\0\0\0\1\1\0\0\1\x7f"s;
    const auto level = "\0\0\0\1\0\0\0"s;
    for (const char flag : {'\0', '\1'}) {
        output = request + flag;
        require(ProjectTerrain(58, output, output) && output == request + flag &&
                    ProjectTerrain(58, level + framed(storage(scaffold) + "tail") + flag, output) &&
                    output == level + framed(storage(bottomFalse) + "tail") + flag,
                "request-mode and inline chunks preserve both biome-update flag values and the biome tail");
    }
    const auto subchunk = std::string(14, '\0') + "\1\0\0\0\1\1"s;
    auto height = "\1\1"s;
    for (char row = 0; row < 16; ++row) height += '\x10' + std::string(16, row);
    const auto maps = height + height + '\0';
    output = subchunk + framed(storage(powered) + "nbt") + maps;
    require(ProjectTerrain(174, output, output) && output == subchunk + framed(storage(unlocked) + "nbt") + maps,
            "subchunks keep both length-prefixed height maps and the block-entity suffix");

    output = "keep";
    require(!ProjectTerrain(21, block(bottomFalse) + "\0\0"s, output) && !ProjectTerrain(21, update + '\0', output) &&
                !ProjectTerrain(110, update, output) && !ProjectTerrain(172, layers(scaffold, bottomFalse), output) &&
                !ProjectTerrain(58, request, output) && !ProjectTerrain(58, request + '\2', output) &&
                !ProjectTerrain(58, level + framed(storage(scaffold)) + '\0', output) &&
                !ProjectTerrain(58, "\0\0\0\0\0\1\0\0\0"sv, output) &&
                !ProjectTerrain(174, subchunk + framed(storage(powered)) + maps.substr(1), output) &&
                !ProjectTerrain(174, subchunk + framed(storage(bottomFalse)) + maps, output) &&
                !ProjectTerrain(175, {}, output) && output == "keep",
            "reject unknown source IDs, partial layers, invalid flags, missing tails, cached and malformed chunks atomically");

    // This source's four-byte signed ID grows to five bytes. Its target just fits before the final flag.
    auto payload = storage(0x07d89310U);
    payload.resize(kP2225ChunkBodyBudget - level.size() - 4 - 1, '\0');
    require(!ProjectTerrain(58, level + framed(payload) + '\1', output) && output == "keep",
            "reserve the biome-update flag within the target budget");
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

void checkTransferProjection(ProtocolId baseProtocol) {
    const ProtocolPair forward{baseProtocol, 2259};
    const ProtocolPair reverse{2259, baseProtocol};
    const auto base = "\3srv\xbc\x4a\1\0"s;
    auto output = base;
    require(ProjectPacket({S2C, forward, 85}, output, output) && output == base + '\0' &&
            ProjectPacket({S2C, reverse, 85}, output, output) && output == base,
            "Transfer adds/removes only the absent UI marker, including aliased bodies");

    const auto rejected = [&](ProtocolPair pair, const std::string& body, BodyDisposition why) {
        const auto projection = ProjectPacket({S2C, pair, 85}, body, output);
        return projection.route == PacketRoute::ModeledBody && projection.body &&
               projection.body->disposition == why && output == base;
    };
    const auto ui = base + '\1' + std::string(10, '\0');
    require(rejected(reverse, ui, BodyDisposition::CannotRepresent) &&
            rejected(reverse, ui.substr(0, ui.size() - 1), BodyDisposition::InvalidBody) &&
            rejected(reverse, base, BodyDisposition::InvalidBody) &&
            rejected(forward, base + '\0', BodyDisposition::InvalidBody),
            "fully validate Transfer framing before refusing a present UI");

    constexpr std::size_t budget = 1024 * 1024;
    // A three-byte string length and four fixed bytes leave no space for the target UI marker.
    const auto exact = "\xf9\xff\x3f"s + std::string(budget - 7, 'a') + "\xbc\x4a\1\0"s;
    require(rejected(forward, exact, BodyDisposition::CapacityExceeded) &&
            rejected(reverse, exact + '\0', BodyDisposition::CapacityExceeded),
            "count the complete source and target Transfer bodies against the budget");
    for (const auto order : {forward, reverse}) {
        const auto wrong = ProjectPacket({C2S, order, 85}, {}, output);
        require(wrong.route == PacketRoute::UnsupportedDirection && !wrong.body && output == base,
                "Transfer has no inbound projection in either protocol order");
    }
}

void checkThirdTransferBinding() {
    checkTransferProjection(2168);
    // Native-checked services fixture: gathering is present with all five optional fields absent.
    const auto gathering = "\x0f" "fixture.invalid\x38\x4a\0\1"s +
        "\x88\x77\x66\x55\x44\x33\x22\x11\x00\xff\xee\xdd\xcc\xbb\xaa\x99"s +
        "\x0a" "experience\0\0\x07" "creator\0\0\0"s;
    auto output = gathering;
    require(ProjectPacket({S2C, {2168, 2259}, 85}, output, output) && output == gathering + '\0' &&
            ProjectPacket({S2C, {2259, 2168}, 85}, output, output) && output == gathering,
            "direct third-version Transfer preserves the nested gathering bytes");
    for (const auto order : {ProtocolPair{2168, 2259}, ProtocolPair{2259, 2168}}) {
        for (PacketId id = 0; id < 1024; ++id) {
            if (id == 85) continue;
            for (auto direction : {C2S, S2C}) {
                require(ClassifyPacket({direction, order, id}) == PacketRoute::UnsupportedProtocolPair,
                        "the Transfer binding must not enable any other packet");
            }
        }
    }
    for (const auto order : {ProtocolPair{2168, 2225}, ProtocolPair{2225, 2168}, ProtocolPair{2259, 2259},
                             ProtocolPair{2193, 2259}, ProtocolPair{2259, 2193}}) {
        const auto refused = ProjectPacket({S2C, order, 85}, gathering, output);
        require(refused.route == PacketRoute::UnsupportedProtocolPair && !refused.body && output == gathering,
                "same-format and unbound Transfer pairs remain outside the rehearsal");
    }
}

void checkThirdSoundBinding() {
    constexpr ProtocolPair forward{2193, 2259};
    constexpr ProtocolPair reverse{2259, 2193};
    constexpr PacketId playSound = 86;
    // 2225 native writer control "play-sound-loop-2-handle-present".
    const auto base = "\x09" "note.harp" "\x22\x82\x01\x2d\0\0\x20\x3f\0\0\xb0\x3f"
                      "\4\0\1\x11\x32\x54\x76\x98\xba\xdc\xfe\0"s;
    const auto preview = base + "\0\0"s;
    auto output = base;
    require(ProjectPacket({S2C, forward, playSound}, output, output) && output == preview &&
            ProjectPacket({S2C, reverse, playSound}, output, output) && output == base,
            "direct PlaySound projection preserves native base bytes in both orders, even when aliased");

    const auto rejected = [&](ProtocolPair pair, std::string_view body, BodyDisposition why) {
        const auto projection = ProjectPacket({S2C, pair, playSound}, body, output);
        return projection.route == PacketRoute::ModeledBody && projection.body &&
               projection.body->disposition == why && output == base;
    };
    const auto delayed = base + "\1\0\0\x80\x3f\0"s;
    const auto attached = base + "\0\1\0"s;
    require(rejected(reverse, delayed, BodyDisposition::CannotRepresent) &&
            rejected(reverse, attached, BodyDisposition::CannotRepresent) &&
            rejected(reverse, delayed + '\0', BodyDisposition::InvalidBody) &&
            rejected(reverse, attached.substr(0, attached.size() - 1), BodyDisposition::InvalidBody) &&
            rejected(reverse, base, BodyDisposition::InvalidBody) &&
            rejected(forward, preview, BodyDisposition::InvalidBody),
            "validate PlaySound framing before refusing delay or attachment and preserve output on failure");

    for (const auto pair : {forward, reverse}) {
        const auto inbound = ProjectPacket({C2S, pair, playSound}, {}, output);
        require(inbound.route == PacketRoute::UnsupportedDirection && !inbound.body && output == base,
                "direct PlaySound has no client-to-server projection");
        for (PacketId id = 0; id < 1024; ++id) {
            if (id == playSound) continue;
            for (const auto direction : {C2S, S2C}) {
                require(ClassifyPacket({direction, pair, id}) == PacketRoute::UnsupportedProtocolPair,
                        "the PlaySound binding must not enable any other packet");
            }
        }
    }
    for (const auto pair : {ProtocolPair{2193, 2225}, ProtocolPair{2225, 2193}, ProtocolPair{2193, 2193},
                            ProtocolPair{2259, 2259}, ProtocolPair{2193, 0}, ProtocolPair{0, 2259}}) {
        const auto unsupported = ProjectPacket({S2C, pair, playSound}, base, output);
        require(unsupported.route == PacketRoute::UnsupportedProtocolPair && !unsupported.body && output == base,
                "same-format and unknown protocol pairs cannot project PlaySound");
    }
}

} // namespace

void runPreviewBackendProjectionTests() {
    checkNegotiationOwnership();
    check2259Routes();
    check2259PlayerCommands();
    check2259CommandAndMovement();
    check2259Terrain();
    checkRouteCategories();
    checkModeledBodies();
    checkTransferProjection(2225);
    checkThirdTransferBinding();
    checkThirdSoundBinding();
}

} // namespace magicstar::tests
