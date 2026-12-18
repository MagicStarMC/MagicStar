#include "MagicStar/PacketAdapters/P924/P924Gameplay.h"
#include "MagicStar/PacketAdapters/Common/LoginFrame.h"
#include "MagicStar/PacketAdapters/P944/P944Actor.h"
#include "MagicStar/PacketAdapters/P944/P944ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P944/P944InitialWorld.h"
#include "MagicStar/PacketAdapters/P944/P944Input.h"
#include "MagicStar/PacketAdapters/P944/P944Inventory.h"
#include "MagicStar/PacketAdapters/P975/P975PacketRoutes.h"
#include "MagicStar/Runtime/IngressConnections.h"
#include "MagicStar/ProtocolRegistry.h"
#include "fixtures/ChestMinecartAddActor.h"

#include <stdexcept>

namespace magicstar::tests {
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string hex(std::string_view input) {
    const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    std::string bytes;
    for (std::size_t i = 0; i < input.size(); i += 2)
        bytes.push_back(static_cast<char>(digit(input[i]) * 16 + digit(input[i + 1])));
    return bytes;
}

void checkOnlineLoginRoute() {
    using namespace packet_adapters;
    constexpr int protocol = 924;
    constexpr auto canonical = ProtocolRegistry::kCanonicalProtocol;
    require(!ProtocolRegistry{}.isEnabled(protocol) && UsesLegacyWorldIdentity(protocol) && UsesLegacyWorldIdentity(944),
            "924 must use canary admission and native PlayerConnect identity publication");
    require(!OwnsLatestIngress(protocol, LatestLoginState::None) &&
            OwnsLatestIngress(protocol, LatestLoginState::AwaitingLogin) &&
            OwnsLatestIngress(protocol, LatestLoginState::Forwarded), "924 ingress is not tied to admission");
    constexpr auto full = R"({"Certificate":"{\"chain\":[\"chain-sample\"]}","AuthenticationType":0,"Token":"oidc-sample"})";
    constexpr auto selfSigned = R"({"Certificate":"{\"chain\":[\"offline-sample\"]}","AuthenticationType":2,"Token":""})";
    for (const std::string_view envelope : {full, selfSigned}) {
        std::string request;
        const auto appendMember = [&](std::string_view member) {
            const auto size = static_cast<std::uint32_t>(member.size());
            for (unsigned shift = 0; shift < 32; shift += 8)
                request.push_back(static_cast<char>(size >> shift));
            request.append(member);
        };
        appendMember(envelope);
        appendMember("signed-client-data-sample");
        auto login = hex("010000039c");
        wire::appendVarUInt32(login, static_cast<std::uint32_t>(request.size()));
        login.append(request);
        const auto framing = InspectLoginPrefix(login, protocol);
        const auto claims = login.substr(5);
        require(framing.status == LoginFrameStatus::Ready &&
                InspectLoginPrefix(login, 944).status == LoginFrameStatus::Invalid &&
                InspectLoginPrefix(std::string_view(login).substr(0, login.size() - 1), protocol).status == LoginFrameStatus::Invalid,
                "924 login framing accepted a foreign protocol or a truncated request");
        SharedWriteLoginProtocolVersion(login, framing, canonical);
        require(InspectLoginPrefix(login, canonical).status == LoginFrameStatus::Ready && login.substr(5) == claims,
                "924 login changed the certificate, token or signed client data");
    }
    BootstrapControlFrame handshake;
    require(ClassifyP975ClientPacket(4) == P975ClientRoute::Bootstrap &&
            ClassifyP975ClientPacket(8) == P975ClientRoute::Bootstrap &&
            InspectP975BootstrapControlFrame(hex("04"), handshake) == BootstrapControlStatus::kValidated &&
            InspectP975BootstrapControlFrame(hex("0400"), handshake) == BootstrapControlStatus::kMalformed &&
            ValidateP975NativeBootstrapBody(3, hex("036a7774")), "924 native encryption handshake route differs");
    SessionMap<int> sessions;
    require(sessions.begin(1, protocol, "connection") == SessionInsertResult::Inserted &&
            sessions.markLoginForwarded(1, "connection", protocol) &&
            !sessions.isAuthenticated(1, "connection", protocol) &&
            sessions.markAuthenticated(1, "connection") &&
            sessions.isAuthenticated(1, "connection", protocol) &&
            !sessions.isAuthenticated(1, "connection", 944) &&
            !sessions.isAuthenticated(1, "stale", protocol), "924 authentication escaped the native session binding");
}
}

void runP924CodecTests() {
    using namespace packet_adapters;
    constexpr auto target = Legacy924Or944::P924;
    checkOnlineLoginRoute();
    {
        std::string shapes("\1\1\1\1\1\1", 6);
        for (int axis = 0; axis < 3; ++axis) shapes.append("\2\0\0\0\0\0\0\200\77", 9);
        shapes.append("\1\4cube\0\0", 8);
        const auto native = shapes + std::string("\1\0", 2);
        std::string output;
        require(ConvertP2225VoxelShapesToP924(native, output) && output == shapes,
                "924 voxel table or local name map changed");
        for (std::size_t n = 0; n < native.size(); ++n)
            require(!ConvertP2225VoxelShapesToP924(std::string_view(native).substr(0, n), output) && output == shapes,
                    "924 accepted a truncated voxel table or changed output on failure");
        require(!ConvertP2225VoxelShapesToP924(native + "x", output), "924 accepted trailing voxel data");
        require(ConvertP2225VoxelShapesToP924(std::string(4, '\0'), output) && output == std::string(2, '\0'),
                "924 empty voxel table");
    }
    for (std::uint32_t id = 340; id <= 345; ++id) require(IsP944OnlyPacket(id), "missing 944-only packet");
    for (std::uint32_t id = 353; id <= 360; ++id)
        require(OmitP975ServerPacket(id) && ClassifyP975ClientPacket(id) == P975ClientRoute::Discard,
                "2225-only packet reached the older route");

    constexpr auto golden = detail::kBlockIntroducedIn944;
    require(ProjectP2225BlockToP944(golden) == golden && !ProjectP2225BlockToP924(golden) &&
            ProjectP2225TerrainToP924(golden) == 0xdbf44120U && !ProjectP2225TerrainToP924(0),
            "924 terrain substitution leaked into strict block projection");
    std::string output;
    auto source = hex("047f06"); // (2, -64, 3) as signed XYZ.
    wire::appendVarUInt32(source, golden);
    source += hex("0100");
    require(ConvertP2225BlockUpdateToP924(21, source, output) == P2225ChunkConversionStatus::Converted,
            "924 update conversion failed");
    auto expected = hex("04c0ffffff0f06");
    wire::appendVarUInt32(expected, 0xdbf44120U);
    expected += hex("0100");
    require(output == expected, "924 negative update Y or runtime ID differs");
    require(!ConvertP2225PositionPacketToP924(303, hex("047f06"), output) && output == expected,
            "truncated OpenSign changed output");
    require(ConvertP2225PositionPacketToP924(303, hex("047f0601"), output) &&
            output == hex("04c0ffffff0f0601"), "924 OpenSign position differs");
    const auto unsetSpawn = hex("00" "ffffffff0fffffffff0fffffffff0f" "06" "ffffffff0fffffffff0fffffffff0f");
    const auto legacyUnset = hex("00" "ffffffff0f8080808008ffffffff0f" "06" "ffffffff0f8080808008ffffffff0f");
    require(ConvertP2225PositionPacketToP924(43, unsetSpawn, output) && output == legacyUnset,
            "924 must preserve the native unset respawn sentinel");
    require(!ConvertP2225PositionPacketToP924(43, hex("0000000006000000"), output) && output == legacyUnset &&
            !ConvertP2225PositionPacketToP924(43, std::string_view(unsetSpawn).substr(0, unsetSpawn.size() - 1), output),
            "924 accepted Undefined with ordinary coordinates or a truncated spawn sentinel");
    const auto playerAction = hex("2a00044006020f0a02");
    require(ConvertP924PlayerActionToP2225(924, playerAction, output, 42) && output == hex("2a0004800106021e0a02") &&
            !ConvertP924PlayerActionToP2225(924, playerAction, output, 43), "924 action coordinates or identity differ");
    const auto actionBoundary = [&](int source) {
        for (int action : {35, 36, 37, 38}) {
            auto request = hex("2a0004ffffffff0f06020f0a02");
            auto expected = hex("2a00040106021e0a02");
            request[1] = expected[1] = static_cast<char>(action * 2);
            const bool supported = action == 35 || (action == 36 && source <= 800) ||
                                   (action == 37 && source >= 748);
            output = "unchanged";
            require(ConvertP924PlayerActionToP2225(source, request, output, 42) == supported &&
                        output == (supported ? expected : "unchanged"), "wrong PlayerAction version boundary");
            const auto published = output;
            for (std::size_t end = 0; end < request.size(); ++end)
                require(!ConvertP924PlayerActionToP2225(source, std::string_view(request).substr(0, end), output, 42) &&
                            output == published, "truncated action published a partial body");
            require(!ConvertP924PlayerActionToP2225(source, request + '\0', output, 42) &&
                        !ConvertP924PlayerActionToP2225(source, request, output, 43) &&
                        !ConvertP924PlayerActionToP2225(source, request, output, 0) && output == published,
                    "action with trailing data or wrong runtime was accepted");
        }
    };
    for (int source : kP121SupportedProtocols) actionBoundary(source);
    actionBoundary(924);
    const auto ack = hex("2a4800000000000000");
    require(!ValidateP975PlayerRequest(36, ack, 42) &&
                !ConvertP924PlayerActionToP2225(799, ack, output, 42) &&
                !ConvertP924PlayerActionToP2225(944, playerAction, output, 42) &&
                !ConvertP924PlayerActionToP2225(800, hex("004800000000000000"), output, 0) &&
                !ConvertP924PlayerActionToP2225(800, hex("2a480000000000008000"), output, 42),
            "reserved action, wrong source layout, zero runtime or malformed face accepted");
    require(ConvertP2225PositionPacketToP924(36, hex("2a1c040106021e0a02"), output) &&
            output == hex("2a1c04ffffffff0f06020f0a02"),
            "924 dimension acknowledgement must translate both block position Y fields");
    const auto chestNbt = hex("0a000802696405436865737400");
    require(ConvertP2225PositionPacketToP924(56, hex("020104") + chestNbt, output) &&
            output == hex("02ffffffff0f04") + chestNbt, "924 must retain chest NBT and translate negative Y");
    require(ConvertP2225ActorToP944<target>(13, fixtures::kChestMinecartAddActor, output, nullptr) ==
            P2225ActorDataConversionStatus::Converted && output.size() < fixtures::kChestMinecartAddActor.size(),
            "924 dropped a shared actor instead of removing unsupported metadata");

    using Inventory = P975InventoryStatus;
    // ClickAir: no claimed block and no item, unsigned Y=64, prediction=1,
    // then the packet ends. 944 would require another cooldown byte.
    const auto itemUse = hex("0002000100044006020000") + std::string(24, '\0') + hex("0001");
    require(ConvertP944TransactionBodyToP2225<target>(itemUse, output, {}) == Inventory::Converted &&
            output == hex("00000200020004800106010000") + std::string(8 + 24, '\0') + hex("000100"),
            "924 item use has wrong Y, prediction, or default cooldown");
    require(ConvertP944TransactionBodyToP2225(itemUse, output, {}) != Inventory::Converted,
            "944 accepted 924 item use with missing cooldown");
    const auto content = hex("00004000") + std::string(8, '\0');
    require(ConvertP2225InventoryContentToP944(content, output, nullptr) == Inventory::Converted &&
            ConvertP2225InventoryContentToP944(content, output, nullptr, target) == Inventory::Unsupported,
            "924 accepted a 944-only container");

    source = hex(
        "5e30000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
        "000000000000000000000000000000000307696e74656765720002ffffffff07626f6f6c65616e00010105666c6f61740003"
        "0000003f00000000000000030000000000000000000000000000012a0000000000000000000000000000000000066f726163"
        "6c650000000000000000000000000000000007312e32362e34300a000040e201000000000000000000000000000000000000"
        "0000000101000006736572766572087363656e6172696f05776f726c64056f776e6572");
    detail::StartGameCursor pos(source);
    pos.var64(); pos.var64(); pos.vars(1); pos.skip(30); pos.string();
    pos.vars(3); pos.boolean(); pos.vars(2);
    const auto yOffset = pos.offset();
    source.replace(yOffset, 1, hex("8001")); // Native ZigZag Y=64.
    detail::P975StartGameSourceView view{};
    using World = StartGameConversionStatus;
    require(detail::ReadP975StartGameSource(source, view) == World::Converted, "bad 924 StartGame fixture");
    const auto join = view.client_generation_offset + 3;
    require(source[join] == '\0', "expected absent join in source fixture");
    P975StartGameSourceMetadata metadata;
    // First eight bytes at offset 959 in the signed BDS 1.26.0.2 StartGame.
    const auto nativeChecksum = hex("a1689971e8a58576");
    require(kVerifiedP924BlockStateChecksum == detail::StartGameCursor(nativeChecksum).little64() &&
            ConvertP2225VanillaStartGameToP924(source, output, metadata) == World::Converted &&
            output.find(nativeChecksum) != std::string::npos &&
            output[yOffset] == 64, "924 StartGame did not preserve nonzero Y");
    expected = output;
    const auto idStrings = hex("06736572766572087363656e6172696f05776f726c64056f776e6572");
    expected.replace(expected.size() - idStrings.size() - 1, 1, hex("0100"));
    source.replace(join, 1, hex("01000000"));
    require(ConvertP2225VanillaStartGameToP924(source, output, metadata) == World::Converted &&
            output == expected, "924 present join must contain only one absent inner field");
    require(ConvertP2225VanillaStartGameToP924(source + '\0', output, metadata) != World::Converted &&
            output == expected, "924 accepted a trailing byte after StartGame");
}
} // namespace magicstar::tests
