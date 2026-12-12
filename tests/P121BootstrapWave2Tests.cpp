#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"
#include "MagicStar/PacketAdapters/Common/LoginFrame.h"
#include "MagicStar/PacketAdapters/P2225/P2225Disconnect.h"
#include "MagicStar/ProtocolRegistry.h"

#include <stdexcept>

namespace magicstar::tests {
namespace {
using namespace packet_adapters;
using namespace std::string_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkLoginFraming() {
    // Two opaque, LE32-sized members. Force the outer length across a VarUInt boundary.
    const auto request = "\x02\0\0\0{}\x80\0\0\0"s + std::string(128, 'x');
    for (int protocol : {818, 819}) {
        const auto frame = [protocol](std::string_view body) {
            auto bytes = "\x01\0\0\x03"s + static_cast<char>(protocol & 0xff);
            wire::appendVarUInt32(bytes, static_cast<std::uint32_t>(body.size()));
            return bytes.append(body);
        };
        auto login = frame(request);
        const auto prefix = InspectLoginPrefix(login, protocol);
        require(prefix.status == LoginFrameStatus::Ready &&
                InspectLoginPrefix(login, protocol == 818 ? 819 : 818).status == LoginFrameStatus::Invalid,
                "1.21.9x login did not match the negotiated protocol");
        const auto original = login;
        SharedWriteLoginProtocolVersion(login, prefix, ProtocolRegistry::kCanonicalProtocol);
        require(login == "\x01\0\0\x08\xb1"s + original.substr(5),
                "1.21.9x login changed bytes outside the protocol number");
        for (std::size_t n = 0; n < request.size(); ++n) {
            require(InspectLoginPrefix(frame(std::string_view(request).substr(0, n)), protocol).status ==
                    LoginFrameStatus::Invalid, "truncated 1.21.9x login marked prepared");
        }
        for (const auto& malformed : {request + 'x', "\xff\xff\xff\xff"s + request,
                                      "\0\0\0\0"s + request.substr(6), request.substr(0, 6) + std::string(4, '\0')}) {
            require(InspectLoginPrefix(frame(malformed), protocol).status == LoginFrameStatus::Invalid,
                    "invalid 1.21.9x login member lengths marked prepared");
        }
    }
}

void checkDisconnectReasons() {
    for (std::uint32_t reason = 0; reason <= 151; ++reason) {
        for (const auto& messages : {"\x01"s, "\0\x03" "bad\x02ok"s}) {
            std::string body;
            wire::appendVarUInt32(body, reason * 2);
            body += messages;
            std::string target = "untouched";
            const bool changed = ProjectP2225DisconnectReasonToP1219x(body, target);
            if (reason >= 122 && reason <= 150) {
                require(changed && target == '\0' + messages,
                        "1.21.9x disconnect lost its message or kept an unknown reason");
            } else {
                require(!changed && target == "untouched",
                        "1.21.9x replaced a shared or out-of-range disconnect reason");
            }
        }
    }
    std::string target = "untouched";
    require(!ProjectP2225DisconnectReasonToP1219x("\xf4\x01\0\x02x"s, target) &&
            !ProjectP2225DisconnectReasonToP1219x("\xf4\x01\x01x"s, target) &&
            target == "untouched", "malformed 1.21.9x disconnect was projected");
}

void checkStartGame() {
    detail::StartGameSnapshot snapshot;
    snapshot.base_game_version = "*";
    snapshot.game_version = "1.26.60";
    snapshot.player_property_nbt = "\x0a\0\0"s;
    snapshot.spawn_y = 127; // Canonical server signed VarInt encoding of -64.
    snapshot.hashes = true;
    snapshot.server_id = "server";
    snapshot.world_id = "world";
    snapshot.scenario_id = "scenario";
    snapshot.owner_id = "owner";
    snapshot.level_id = "level";
    snapshot.world_name = "name";
    snapshot.template_content_identity = "template";
    snapshot.rewind_history_size = 20;
    snapshot.server_authoritative_block_breaking = true;
    snapshot.authoritative_sound = true;
    detail::StartGameWriter writer;
    detail::WriteStartGameWorld(writer, snapshot, {{}, 1234, true});
    writer.bytes.insert(46, 1, '\0'); // Native editor migration, after ExportedFromEditor.
    writer.boolean(false);
    detail::WriteStartGameIds(writer, snapshot);
    const auto& source = writer.bytes;
    const auto levelFields = "\x05level\x04name\x08template\0"s;
    const auto telemetry = "\x06server\x05world\x08scenario"s;
    for (int protocol : {776, 786, 800, 818, 819}) {
        P975StartGameSourceMetadata metadata;
        std::string output;
        using Status = StartGameConversionStatus;
        require(ConvertP2225VanillaStartGameToP121(source, output, metadata, protocol) == Status::Converted &&
                metadata.hashes && metadata.client_generation && metadata.checksum == 1234,
                "Wave 2 StartGame source contract was not projected");
        const auto oldPrefix = protocol < 818 ? telemetry + levelFields + "\x04" :
            telemetry + "\x05owner" + levelFields;
        require(output.find(oldPrefix + "\x28\x01") != std::string::npos,
                "Wave 2 StartGame level settings have the wrong telemetry or movement layout");
        require(output.find("\xc0\xff\xff\xff\x0f") != std::string::npos &&
                output.ends_with(std::string(24, '\0') + "\0\1\1"s),
                "Wave 2 StartGame spawn, checksum or authoritative sound trailer differs");
        const auto intact = output;
        require(ConvertP2225VanillaStartGameToP121(std::string_view(source).substr(0, source.size() - 1),
                    output, metadata, protocol) == Status::InvalidCanonicalBody && output == intact,
                "truncated Wave 2 StartGame changed output");
    }
}

void checkResourcePacks() {
    using Status = ResourcePackConversionStatus;
    const auto info = "\x01\0\0\x01"s + std::string(18, '\0');
    const auto stack = "\x01\0\x01*"s + std::string(5, '\0') + '\1';
    for (int protocol : {776, 786, 800, 818, 819}) {
        const auto expectedInfo = protocol < 818 ? "\x01"s + std::string(21, '\0') : info + '\0';
        std::string output = "untouched";
        require(ConvertP2225ResourcePacksInfoToP121(protocol, info, output) == Status::Converted &&
                output == expectedInfo, "Wave 2 resource pack info has the wrong flags or pack count");
        require(ConvertP2225ResourcePacksInfoToP121(protocol, info + '\0', output) == Status::InvalidBody &&
                output == expectedInfo, "malformed resource pack info changed output");
        const auto expectedStack = "\x01\0"s + stack.substr(1);
        require(ConvertP2225ResourcePackStackToP121(protocol, stack, output) == Status::Converted &&
                output == expectedStack, "Wave 2 pack stack lost the behavior count or editor flag");
        require(ConvertP2225ResourcePackStackToP121(protocol, stack + '\0', output) == Status::InvalidBody &&
                output == expectedStack, "malformed resource pack stack changed output");
    }
}

void checkBiomes() {
    using Status = P944BiomeStatus;
    using detail::NetworkNbtValueView;
    auto source = "\x01\0\0\x01\0\x00\x00\x80\x3f\x00\x00\x00\x3f"s + std::string(12, '\0') +
        "\0\0\xff\xff\x01\x01\x01\x01\0\0\x02\x06plains\x06" "animal"s;
    for (int protocol : {776, 786, 800, 818, 819}) {
        std::string output = "untouched";
        require(ConvertP2225ServerBiomesToP121(protocol, source, output) == Status::Converted,
                "Wave 2 biome directory failed");
        if (protocol < 800) {
            detail::PacketCursor cursor(output);
            NetworkNbtValueView root;
            bool temperature = false, rainfall = false, water = false, tags = false;
            require(detail::ReadNetworkNbtCompoundView(cursor, output, root) && cursor.finished() &&
                    detail::VisitNetworkNbtFields(root, [&](std::string_view name, NetworkNbtValueView biome) {
                        return name == "plains" && detail::VisitNetworkNbtFields(biome,
                            [&](std::string_view key, NetworkNbtValueView value) {
                                if (key == "temperature") temperature = value.type == 5 &&
                                    value.payload == "\x00\x00\x80\x3f"s;
                                if (key == "downfall") rainfall = value.type == 5 &&
                                    value.payload == "\0\0\0\x3f"s;
                                if (key == "waterColorR") water = value.type == 5 &&
                                    value.payload == "\x00\x00\x80\x3f"s;
                                if (key == "tags") tags = value.type == 9 && value.payload == "\x08\x02\x06" "animal"s;
                                return true;
                            });
                    }) && temperature && rainfall && water && tags,
                    "Wave 2 network NBT biome lost climate, water or tags");
        } else {
            auto expected = source;
            expected.insert(3, 1, '\1');
            expected.replace(14, 4, 16, '\0');
            require(output == expected, "Wave 2 structured biomes need optional ID and four spore densities");
            auto absent = source;
            absent.replace(3, 2, "\xff\xff");
            expected.replace(3, 3, 1, '\0');
            require(ConvertP2225ServerBiomesToP121(protocol, absent, output) == Status::Converted &&
                    output == expected, "absent Wave 2 biome ID did not use the optional sentinel");
        }
        const auto intact = output;
        auto badTag = source;
        badTag[32] = '\2'; // Reference is outside the two-entry dictionary.
        require(ConvertP2225ServerBiomesToP121(protocol, badTag, output) == Status::Malformed &&
                ConvertP2225ServerBiomesToP121(protocol, source + '\0', output) == Status::Malformed &&
                output == intact, "malformed Wave 2 biome directory changed output");
    }
}
} // namespace

void RunP121BootstrapWave2Tests() {
    checkLoginFraming();
    checkDisconnectReasons();
    checkStartGame();
    checkResourcePacks();
    checkBiomes();
}
} // namespace magicstar::tests
