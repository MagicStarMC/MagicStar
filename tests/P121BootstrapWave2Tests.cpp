#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"
#include "MagicStar/PacketAdapters/P121/P898EnchantOptions.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/PacketAdapters/Common/LoginFrame.h"
#include "MagicStar/PacketAdapters/P2225/P2225Disconnect.h"
#include "MagicStar/PacketAdapters/P944/P944Input.h"
#include "MagicStar/ProtocolRegistry.h"

#include <stdexcept>

namespace magicstar::tests {
namespace {
using namespace packet_adapters;
using namespace std::string_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkP898EnchantOptions() {
    const auto recipe = "\xff\xff\xff\xff\x0f"s;
    const auto first = "\x1e\0\0\0\0\1\0\1\1\x09\2\1\x29\3\x03sky"s + recipe;
    const auto second = "\1\0\0\0\0\0\0\0\x81\1"s;
    const auto third = "\2\0\0\0\0\1\x0f\1\0\0\x7f"s;
    const auto source = '\3' + first + '\x80' + second + '\xff' + third;
    const auto expected = '\3' + first + "\x80\1"s + second + "\xff\1"s + third;
    std::string output = "untouched";
    require(ConvertP2225EnchantOptionsToP898(898, "\0"s, output) && output == "\0"s,
            "empty 898 enchantment table did not clear its options");
    require(ConvertP2225EnchantOptionsToP898(898, source, output) && output == expected,
            "898 enchantment costs, groups or recipe IDs changed");
    for (std::size_t i = 0; i < source.size(); ++i) {
        require(!ConvertP2225EnchantOptionsToP898(898, std::string_view(source).substr(0, i), output) &&
                output == expected, "truncated 898 enchantment options changed output");
    }
    auto unknownType = first;
    unknownType[12] = '\x2a';
    for (const auto& malformed : {source + '\0', "\x80\0"s, '\1' + unknownType,
            '\4' + first + first + first + first, "\1\1\0\0\0\0\x7f"s + first,
            "\1\1\0\0\0\0\0\0\0\x7f\0"s, '\1' + first.substr(0, first.size() - 1) + '\x10'}) {
        require(!ConvertP2225EnchantOptionsToP898(898, malformed, output) && output == expected,
                "malformed or unsupported 898 enchantment options changed output");
    }
    for (const int protocol : {860, 924, 944}) {
        require(!ConvertP2225EnchantOptionsToP898(protocol, source, output) && output == expected,
                "898 enchantment projection leaked to another client protocol");
    }

    const auto craft = "\1\1\1\x0c"s + recipe + "\1\0\0\0\0\0"s;
    const auto submitted = "\1\1\1\x0a\x0c"s + recipe + "\1\0\0\0\0\0"s;
    require(ConvertP121ItemStackRequestBodyToP2225(898, craft, output, {}, ProjectP2225BlockToP924) ==
            ItemStackRequestConversionStatus::Converted && output == submitted,
            "898 CraftRecipe did not submit the original enchantment network ID");
}

void checkLegacyEnchantDispatch() {
    const auto check = [](int protocol) {
        const bool p121 = P121ReadinessBit(protocol) != 0;
        const unsigned maximum = protocol < 898 ? 40 : 41;
        const auto option = [](unsigned type, std::uint32_t recipe) {
            auto bytes = "\x02\0\0\0\1\x09\2\1"s;
            bytes.push_back(static_cast<char>(type));
            bytes += "\x03\1\x0f\1\x03sky"s;
            wire::appendVarUInt32(bytes, recipe);
            return bytes;
        };
        const auto first = option(9, 129);
        const auto second = option(maximum, 0xffffffffU);
        const auto third = option(0, 16384);
        const auto one = "\1\x1e"s + first;
        const auto three = "\3\x1e"s + first + '\x80' + second + '\xff' + third;
        const auto projected = "\3\x1e"s + first + "\x80\1"s + second + "\xff\1"s + third;
        require(!OmitP975ServerPacket(146) && !IsP944OnlyPacket(146) &&
                    !IsUnavailableEarlyP121Packet(protocol, 146) &&
                    !ValidateP975NativeBootstrapBody(146, one) && !ValidateP975NativeGameplayBody(146, one),
                "enchantment options must reach the dedicated target dispatcher");
        unsigned sends = 0;
        std::string captured;
        auto send = [&](std::string body) { ++sends; captured = std::move(body); return true; };
        require(DispatchLegacyEnchantOptions(protocol, "\0"s, send) && captured == "\0"s &&
                    DispatchLegacyEnchantOptions(protocol, one, send) && captured == one &&
                    DispatchLegacyEnchantOptions(protocol, three, send) && captured == projected && sends == 3,
                "clear, one and three options must reach the validated send with matching IDs");
        for (std::size_t len = 0; len < three.size(); ++len)
            require(!DispatchLegacyEnchantOptions(protocol, std::string_view(three).substr(0, len), send),
                    "truncated options must not reach the sender");
        require(!DispatchLegacyEnchantOptions(protocol, "\1\1"s + option(maximum + 1, 129), send) &&
                    !DispatchLegacyEnchantOptions(protocol, three + '\0', send) && sends == 3 &&
                    !DispatchLegacyEnchantOptions(protocol, one, [](std::string) { return false; }),
                "unknown enchantments, trailing bytes or an unavailable recipient cannot succeed");

        const auto route = p121 ? ClassifyP121ClientPacket(protocol, 147) : ClassifyP975ClientPacket(protocol, 147);
        require(route == P975ClientRoute::World, "enchantment selections must reach the item request converter");
        for (std::uint32_t id : {129U, 16384U, 0xffffffffU}) {
            std::string recipe, submitted;
            wire::appendVarUInt32(recipe, id);
            const auto craft = "\1\1\1\x0c"s + recipe + (protocol <= 686 ? ""s : "\1"s) + std::string(5, '\0');
            const auto expected = "\1\1\1\x0a\x0c"s + recipe + "\1\0\0\0\0\0"s;
            const auto header = "\x93\1"s;
            const auto status = p121
                ? ConvertP121ItemStackRequestBodyToP2225(protocol, craft, submitted, {}, ProjectP2225BlockToP924)
                : convertP1001ItemStackRequestFrameToP2225(header + craft, submitted, nullptr, {},
                    protocol == 924 ? ProjectP2225BlockToP924 : ProjectP2225BlockToP944, protocol == 924 ? 63 : 66);
            require(status == ItemStackRequestConversionStatus::Converted && submitted == (p121 ? expected : header + expected),
                    "CraftRecipe must preserve the selected network ID on the BDS path");
        }
    };
    for (const int protocol : kP121SupportedProtocols) check(protocol);
    check(924);
    check(944);
    for (const int protocol : {0, 820, 899, 975, 1001, 2225, 2259})
        require(!DispatchLegacyEnchantOptions(protocol, "\0"s, [](std::string) { return true; }),
                "only explicitly supported legacy targets can dispatch options");
}

void checkLoginFraming() {
    // Two opaque, LE32-sized members. Force the outer length across a VarUInt boundary.
    const auto request = "\x02\0\0\0{}\x80\0\0\0"s + std::string(128, 'x');
    for (int protocol : kP121SupportedProtocols) {
        const auto frame = [protocol](std::string_view body) {
            auto bytes = "\x01\0\0"s + static_cast<char>(protocol >> 8) + static_cast<char>(protocol & 0xff);
            wire::appendVarUInt32(bytes, static_cast<std::uint32_t>(body.size()));
            return bytes.append(body);
        };
        auto login = frame(request);
        const auto prefix = InspectLoginPrefix(login, protocol);
        require(prefix.status == LoginFrameStatus::Ready &&
                InspectLoginPrefix(login, protocol == 818 ? 819 : 818).status == LoginFrameStatus::Invalid,
                "1.21 login did not match the negotiated protocol");
        const auto original = login;
        SharedWriteLoginProtocolVersion(login, prefix, ProtocolRegistry::kCanonicalProtocol);
        require(login == "\x01\0\0\x08\xb1"s + original.substr(5),
                "1.21 login changed bytes outside the protocol number");
        require(InspectLoginPrefix(std::string_view(original).substr(0, original.size() - 1), protocol).status ==
                    LoginFrameStatus::Invalid && InspectLoginPrefix(original + 'x', protocol).status ==
                    LoginFrameStatus::Invalid, "1.21 login accepted a mismatched request size");
        if (!IsP1219xProtocol(protocol)) continue;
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
    std::string legacy;
    require(ProjectP2225DisconnectToP686("\x6a\0\3bad\2ok"s, legacy) && legacy == "\x6a\0\2ok"s,
            "single-message disconnect exposed the unfiltered string");
    require(ProjectP2225DisconnectToP686("\xf4\1\0\3bad\0"s, legacy) && legacy == "\0\0\3bad"s,
            "single-message disconnect lost the only message or a new reason leaked");
    require(ProjectP2225DisconnectToP686("\x6a\1"s, legacy) && legacy == "\x6a\1"s &&
            ProjectP2225DisconnectToP686("\0\0\0\0"s, legacy) && legacy == "\0\0\0"s,
            "hidden and empty disconnects were conflated");
    const auto longText = "\x82\1"s + std::string(130, 'x');
    auto native = "\x80\1\0\3bad"s + longText;
    require(ProjectP2225DisconnectToP686(native, native) && native == "\x80\1\0"s + longText,
            "in-place disconnect lost a multibyte length");
    const auto before = legacy;
    for (auto invalid : {"\0\0\3bad\2x"s, "\0\1x"s, "\0\0\0\0x"s, "\0\2"s, "\1\1"s, "\xae\2\1"s})
        require(!ProjectP2225DisconnectToP686(invalid, legacy) && legacy == before,
                "invalid disconnect changed output");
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

void checkClientDisconnect() {
    const auto single = "\x1c\0\3bye"s;
    const auto dual = single + "\x02ok"s;
    const auto hidden = "\x1c\1"s;
    for (int protocol : {685, 686, 712, 818, 819, 844, 859, 860, 898, 924, 944, 975}) {
        std::string output;
        const auto& visible = protocol <= 686 ? single : dual;
        require(ConvertLegacyDisconnectToP2225(protocol, visible, output) &&
                output == (protocol <= 686 ? single + '\0' : dual) &&
                detail::ValidateNativeDisconnectBody(output, 150),
                "visible disconnect did not match the native two-string layout");
        require(ConvertLegacyDisconnectToP2225(protocol, hidden, output) && output == hidden,
                "hidden disconnect acquired a message");
        const auto last = protocol < 859 ? 121U : 124U;
        std::string boundary;
        wire::appendVarUInt32(boundary, last * 2);
        boundary.push_back('\1');
        require(ConvertLegacyDisconnectToP2225(protocol, boundary, output) && output == boundary,
                "last supported disconnect reason rejected");
        auto unknown = boundary;
        unknown[0] = static_cast<char>((last + 1) * 2);
        for (const auto& invalid : {unknown, hidden + '\0', visible + '\0', visible.substr(0, visible.size()-1),
                                    "\1\1"s, "\0\2"s, "\0\0"s, std::string(kBootstrapControlFrameBudget + 1, '\0')})
            require(!ConvertLegacyDisconnectToP2225(protocol, invalid, output) && output == boundary,
                    "malformed client disconnect escaped or changed the old output");
    }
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
        const auto oldPrefix = protocol < 818 ? telemetry + levelFields + (protocol == 776 ? "\x02" : "\x04") :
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
    checkP898EnchantOptions();
    checkLegacyEnchantDispatch();
    checkLoginFraming();
    checkDisconnectReasons();
    checkClientDisconnect();
    checkStartGame();
    checkResourcePacks();
    checkBiomes();
}
} // namespace magicstar::tests
