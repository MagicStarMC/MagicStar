#include "fixtures/P121World.h"
#include "fixtures/PlayerRoster.h"
#include "MagicStar/PacketAdapters/Common/LegacyPlayerNotices.h"
#include "MagicStar/PacketAdapters/P121/P121Camera.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/PacketAdapters/P2225/P2225Emote.h"
#include "MagicStar/PacketAdapters/P2225/P2225Disconnect.h"
#include "MagicStar/PacketAdapters/P944/P944Actor.h"
#include "MagicStar/PacketAdapters/P975/P975PlayerPresentation.h"

#include <fstream>
#include <stdexcept>

using namespace magicstar::packet_adapters;
using namespace magicstar::tests::fixtures;
using namespace magicstar::tests::world121;

namespace {
void exportWorld(int protocol) {
    const auto save = [&](const char* kind, const std::string& bytes) {
        std::ofstream file;
        file.exceptions(std::ios::badbit | std::ios::failbit);
        file.open(std::to_string(protocol) + "." + kind, std::ios::binary);
        file << bytes;
        file.close();
    };
    std::string embedded, target;
    if (protocol < 776 && BuildP121EmbeddedItemRegistry(kProjectedRegistry, embedded) != ItemRegistryStatus::Converted)
        throw std::runtime_error("embedded items");
    P975StartGameSourceMetadata metadata;
    if (ConvertP2225VanillaStartGameToP121(canonicalStartGame(), target, metadata, protocol, nullptr, embedded) !=
        StartGameConversionStatus::Converted) throw std::runtime_error("start game");
    save("start", target);
    if (protocol >= 776) save("items", kProjectedRegistry);
    if (ConvertP2225ResourcePacksInfoToP121(protocol, kPackInfo, target) != ResourcePackConversionStatus::Converted)
        throw std::runtime_error("pack info");
    save("info", target);
    if (ConvertP2225ResourcePackStackToP121(protocol, kPackStack, target) != ResourcePackConversionStatus::Converted)
        throw std::runtime_error("pack stack");
    save("stack", target);
    if (ConvertP2225ServerBiomesToP121(protocol, kBiomes, target) != P944BiomeStatus::Converted)
        throw std::runtime_error("biomes");
    save("biome", target);

    // Exercise the boundaries between Set, Fade, Target, FOV and attachment
    // with nonzero values on both sides of each version-specific field.
    const auto camera =
        "\1\1\0\0\0\0\0\0\0" // Preset 1, no ease, position, rotation or facing
        "\1\0\0\x80\x3f\0\0\0\x40" // View offset
        "\1\0\0\0\0\0\0\0\0\0\0\x40\x40\1\1\1" // Entity offset, default, ignore
        "\1\0\1\1\0\0\x80\x3f\0\0\0\x40\0\0\x40\x40" // Clear false, fade times
        "\1\0\0\x80\x3f\0\0\0\0\0\0\0\0" // Red
        "\1\0\x2a\0\0\0\0\0\0\0\1\0" // Target 42, remove false
        "\1\0\0\xb4\x42\0\0\x80\x3f\6linear\0" // FOV
        "\1\0\0\x80\x3f\1\1\0\0\0\0\0\0\0\0\0\0\0\0" // Inline, linear, one point
        "\1\0\0\x80\x3f\0\0\x80\x3f\7in_quad"
        "\1\0\0\0\0\0\0\x34\x42\0\0\0\0\0\0\x80\x3f\6linear"
        "\0\0\1\xd6\xff\xff\xff\xff\xff\xff\xff\1\0"s;
    if (!ConvertLegacyCameraInstruction(protocol, camera, 2, target))
        throw std::runtime_error("camera instruction");
    save("camera", target);
    if (!ConvertLegacyCameraInstruction(protocol, camera, 1, target))
        throw std::runtime_error("camera without matching preset");
    save("camera-unbound", target);

    const auto roster = '\4' + visitor.rosterAdd() + resident.rosterAdd() + visitor.rosterRemove() + visitor.rosterAdd();
    std::vector<std::string> groups;
    constexpr std::array<std::uint32_t, 2> mapped{0, 3};
    const auto colour = protocol < 800 ? LegacyPlayerListColour::Absent : LegacyPlayerListColour::Present;
    if (ConvertP2225PlayerListToP975(roster, groups, colour, mapped) != PlayerListConversionStatus::Converted ||
        groups.size() != 3) throw std::runtime_error("roster");
    save("list", groups[0]);
    save("remove", groups[1]);
    save("rejoin", groups[2]);

    // Same synthetic player as the 975 actor test, with the visitor's UUID.
    auto player =
        "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x06\x70\x6c\x61\x79\x65\x72\x80"
        "\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
        "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\xf4\x01\x03\x00\x07\x01\xf5\x01\x00\x24"
        "\xff\xff\x01\x0a\x00\x00\x08\x04\x00\x6e\x61\x6d\x65\x0c\x00\x6f\x70\x61\x71\x75\x65\xe5\xae\x9e"
        "\xe4\xbd\x93\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x04\x00\x07\x07\x02\x04\x04\x04\x06\xe5\xae"
        "\x9e\xe4\xbd\x93\x07\x01\x01\x2c\x01\x26\x03\x03\x00\x00\xa0\x3f\x00\x00\x9d\xff\xff\xff\xff\xff"
        "\xff\xff\x00\x00\x01\x01\x00\x00\x04\x00\x00\x00\x04\x00\x00\xcd\xcc\x4c\x3d\x00\x00\x80\x3f\xcd"
        "\xcc\xcc\x3d\x00\x00\x06\x64\x65\x76\x69\x63\x65\x07\x00\x00\x00"s;
    player.replace(0, 16, visitor.uuid());
    if (ConvertP2225ActorToP944<Legacy924Or944::P924>(12, player, target, nullptr, protocol) !=
        P2225ActorDataConversionStatus::Converted) throw std::runtime_error("add player");
    save("player", target);
    const auto damage = "\3\6\xff\xff\0\x80\0\10\2\0"s;
    if (protocol <= 844) {
        if (!ConvertP2225ArmorDamageToP121(protocol, damage, target)) throw std::runtime_error("armor damage");
        save("damage", target);
    } else {
        if (!ValidateP975NativeGameplayBody(149, damage)) throw std::runtime_error("native armor damage");
        save("damage", damage);
    }
    const auto notice = [&](unsigned id, const std::string& body) {
        if (!ProjectLegacyPlayerNotice(protocol, id, body, target, 300))
            throw std::runtime_error("notice " + std::to_string(id));
        save(std::to_string(id).c_str(), target);
    };
    notice(38, "\1\2\x80\1"s);
    notice(74, "\x81\1\0\3raw\4safe\0\0\x80\x3f\7\4"s);
    notice(75, "\xac\2\0"s);
    notice(87, "\3pop\0\0"s);
    notice(88, "\4\3raw\1\x80\1\0\2" "42\1x\4safe"s);
    notice(100, "\xac\2\2{}"s);
    notice(103, "\xac\2\2{}"s);
    notice(104, "\2" "42"s);
    notice(106, "\3obj"s);
    notice(107, "\7sidebar\3obj\5Title\5dummy\2"s);
    notice(118, "\2\1"s + std::string(12, '\0') + "\4test\1\2{}"s);
    notice(164, "\21cleardebugmarkers\0"s);
    notice(176, "\4test\x80\1"s);
    notice(179, "\1"s);
    notice(186, "\2Hi\3msg"s);
    if (protocol >= 686) notice(310, {});
    if (protocol >= 800) notice(326, "\x81\1\0\0"s + std::string(12, '\0'));
    if (protocol >= 859) notice(325, "\x81\1\x80\1\2\16setintoverride\xff\xff\xff\xff"s);
    const auto hud = "\3\0\24\30\2"s;
    if (protocol <= 776) {
        if (!ConvertP2225SetHudToP776(hud, target)) throw std::runtime_error("legacy HUD");
        save("308", target);
    } else notice(308, hud);
    const auto disconnect = [&](const char* name, const std::string& body) {
        if (protocol <= 686) {
            if (!ProjectP2225DisconnectToP686(body, target)) throw std::runtime_error("legacy disconnect");
            save(name, target);
        } else save(name, body);
    };
    disconnect("visible", "\x6a\0\3bad\2ok"s);
    disconnect("plain", "\x6a\0\3bye\0"s);
    disconnect("hidden", "\x6a\1"s);
    const auto emote = "\x82\1\4wave\xac\2\3" "123\2pc\3"s;
    if (protocol <= 712) {
        if (!ConvertP2225EmoteToP712(emote, target)) throw std::runtime_error("legacy emote");
        save("emote", target);
    } else {
        if (!ValidateEmoteBroadcast(emote)) throw std::runtime_error("emote");
        save("emote", emote);
    }
}
} // namespace

int main() {
    for (int protocol : kP121SupportedProtocols) exportWorld(protocol);
}
