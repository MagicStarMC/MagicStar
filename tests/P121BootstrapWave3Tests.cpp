#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"
#include "fixtures/P121World.h"

#include <stdexcept>

namespace magicstar::tests {
namespace {
using namespace packet_adapters;
using namespace std::string_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

using namespace world121;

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
    require(beforeCorrelation != std::string::npos && beforeCorrelation > 0 && reference[beforeCorrelation - 1] == 2,
            "expected server-authoritative movement and block count");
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

void checkTrimData() {
    const P975NativeIdentifierPolicy names{nullptr, [](const void*, P975NativeIdentifierKind, std::string_view name) {
        return name == "minecraft:iron_ingot";
    }};
    const auto iron = "\4iron\0\x14minecraft:iron_ingot"s;
    const auto resin = "\5resin\3\xc2\xa7v\x15minecraft:resin_brick"s;
    const auto expected = "\0\1"s + iron;
    std::string output;
    require(ConvertPreResinTrimData("\0\2"s + resin + iron, output, names) && output == expected &&
            ConvertPreResinTrimData("\0\2"s + iron + resin, output, names) && output == expected &&
            ConvertPreResinTrimData(expected, output, names) && output == expected, "legacy trim material count");
    require(!ConvertPreResinTrimData("\0\2"s + resin + resin, output, names) &&
            !ConvertPreResinTrimData(expected + 'x', output, names) &&
            !ConvertPreResinTrimData(expected, output, {}) && output == expected, "invalid trim data was published");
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
    checkTrimData();
    checkBiomes();
}
} // namespace magicstar::tests
