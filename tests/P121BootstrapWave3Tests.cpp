#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"

#include <stdexcept>

namespace magicstar::tests {
namespace {
using namespace packet_adapters;
using namespace std::string_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string canonicalStartGame() {
    detail::StartGameSnapshot snapshot;
    snapshot.base_game_version = "*";
    snapshot.game_version = "1.26.60";
    snapshot.player_property_nbt = "\x0a\0\0"s;
    snapshot.spawn_y = 127;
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
    return writer.bytes;
}

const auto kProjectedRegistry = "\x01\x0f" "minecraft:stone\xf6\xff\x01\x04\x0a\0\0"s;
const auto kEmbeddedRegistry = "\x01\x0f" "minecraft:stone\xf6\xff\x01"s;
const auto kPackUuidWire = "\x07\x06\x05\x04\x03\x02\x01\0\x0f\x0e\x0d\x0c\x0b\x0a\x09\x08"s;
const auto kPackUuidText = "\x24" "00010203-0405-0607-0809-0a0b0c0d0e0f"s;
const auto kPackFields = "\x03" "1.0\x2a"s + std::string(7, '\0') + "\x01k\0\x01i"s;
const auto kPackUrl = "\x15https://example.test/"s;
const auto kPackInfo = "\x01\x01\0\x01"s + std::string(16, '\0') + "\x03" "2.0\x01"s +
                       kPackUuidWire + kPackFields + "\0\x01\x01"s + kPackUrl;
const auto kPackStack = "\x01\x01"s + kPackUuidText + "\x03" "1.0\0\x01*"s + std::string(5, '\0') + '\1';
const auto kBiomes = "\x01\0\0\x01\0\x00\x00\x80\x3f\x00\x00\x00\x3f"s + std::string(12, '\0') +
                    "\0\0\xff\xff\x01\x01\x01\x01\0\0\x02\x06plains\x06" "animal"s;

void checkStartGame() {
    using Status = StartGameConversionStatus;
    std::string embedded;
    require(BuildP121EmbeddedItemRegistry(kProjectedRegistry, embedded) == ItemRegistryStatus::Converted &&
            embedded == kEmbeddedRegistry, "old inline registry changed name, signed ID or flag");
    require(BuildP121EmbeddedItemRegistry(kProjectedRegistry + '\0', embedded) == ItemRegistryStatus::Malformed &&
            embedded == kEmbeddedRegistry, "malformed modern registry modified output");
    const auto source = canonicalStartGame();
    P975StartGameSourceMetadata metadata;
    std::string reference;
    require(ConvertP2225VanillaStartGameToP121(source, reference, metadata, 776) == Status::Converted,
            "Wave 2 reference StartGame failed");
    const auto beforeCorrelation = reference.find("\x28\x01"s + std::string(10, '\0'));
    require(beforeCorrelation != std::string::npos, "expected movement settings and block count");
    reference.insert(beforeCorrelation + 12, embedded);
    for (int protocol : {685, 686, 712, 729, 748, 766}) {
        std::string output = "unchanged";
        require(ConvertP2225VanillaStartGameToP121(source, output, metadata, protocol) == Status::UnsupportedWorld &&
                output == "unchanged", "Wave 3 StartGame requires an embedded item registry");
        const auto duplicate = "\x02"s + embedded.substr(1) + embedded.substr(1);
        require(ConvertP2225VanillaStartGameToP121(source, output, metadata, protocol, nullptr, duplicate) ==
                Status::UnsupportedWorld && output == "unchanged", "duplicate inline items were accepted");
        require(ConvertP2225VanillaStartGameToP121(source, output, metadata, protocol, nullptr, embedded) ==
                Status::Converted && output == reference && metadata.hashes && metadata.checksum == 1234,
                "Wave 3 StartGame embedded registry is misplaced");
        require(ConvertP2225VanillaStartGameToP121(source + '\0', output, metadata, protocol, nullptr, embedded) ==
                Status::InvalidCanonicalBody && output == reference, "malformed StartGame modified output");
    }
}

void checkResourcePacks() {
    using Status = ResourcePackConversionStatus;
    for (int protocol : {685, 686, 712, 729, 748, 766}) {
        auto expected = "\x01\x01\0"s;
        if (protocol <= 712) expected.append(3, '\0');
        if (protocol == 766) expected.append(std::string(16, '\0') + "\x03" "2.0"s);
        expected.append("\x01\0"s);
        expected.append(protocol == 766 ? kPackUuidWire : kPackUuidText);
        expected.append(kPackFields);
        expected.append(protocol < 712 ? "\0\x01"s : "\0\x01\x01"s);
        if (protocol < 748) {
            expected.append("\x01\x28"s + kPackUuidText.substr(1) + "_1.0");
        }
        expected.append(kPackUrl);
        std::string output;
        require(ConvertP2225ResourcePacksInfoToP121(protocol, kPackInfo, output) == Status::Converted &&
                output == expected, "Wave 3 resource pack announcement differs");
        require(ConvertP2225ResourcePacksInfoToP121(protocol, kPackInfo + '\0', output) == Status::InvalidBody &&
                output == expected, "malformed resource pack announcement modified output");
        const auto expectedStack = "\x01\0"s + kPackStack.substr(1);
        require(ConvertP2225ResourcePackStackToP121(protocol, kPackStack, output) == Status::Converted &&
                output == expectedStack, "Wave 3 resource stack needs its legacy behavior count");
    }
}

void checkBiomes() {
    std::string reference;
    using Status = P944BiomeStatus;
    require(ConvertP2225ServerBiomesToP121(776, kBiomes, reference) == Status::Converted,
            "Wave 2 NBT biome reference failed");
    for (int protocol : {685, 686, 712, 729, 748, 766}) {
        std::string output;
        require(ConvertP2225ServerBiomesToP121(protocol, kBiomes, output) == Status::Converted &&
                output == reference, "Wave 3 needs the NBT biome directory");
    }
}
} // namespace

void RunP121BootstrapWave3Tests() {
    checkStartGame();
    checkResourcePacks();
    checkBiomes();
}
} // namespace magicstar::tests
