#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"
#include "MagicStar/PacketAdapters/P121/Data/P121RegistryDelta.h"
#include "MagicStar/PacketAdapters/P121/P121ActorDirectory.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/PacketAdapters/P121/P121InitialLoading.h"
#include "MagicStar/PacketAdapters/Common/LoginFrame.h"
#include "MagicStar/PacketAdapters/P1001/P1001Ingress.h"
#include "MagicStar/PacketAdapters/P1001/P1001ItemStackRequest.h"
#include "MagicStar/PacketAdapters/P944/P944Actor.h"
#include "MagicStar/PacketAdapters/P944/P944ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P944/P944Gameplay.h"
#include "MagicStar/PacketAdapters/P944/P944Inventory.h"
#include "MagicStar/PacketAdapters/P944/P944Registry.h"
#include "MagicStar/ProtocolRegistry.h"
#include "MagicStar/Runtime/IngressConnections.h"
#include "fixtures/ChestMinecartAddActor.h"

#include <stdexcept>

namespace magicstar::tests {
namespace {
using namespace packet_adapters;
using namespace std::string_literals;
using Status = StartGameConversionStatus;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string hex(std::string_view text) {
    auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    std::string bytes;
    for (std::size_t i = 0; i < text.size(); i += 2)
        bytes.push_back(static_cast<char>(digit(text[i]) * 16 + digit(text[i + 1])));
    return bytes;
}

void checkP898LoginFrame() {
    // Keep both members opaque and exercise a multi-byte length prefix.
    const auto request = hex("020000007b7d80000000") + std::string(128, 'x');
    auto login = hex("0100000382");
    wire::appendVarUInt32(login, static_cast<std::uint32_t>(request.size()));
    login.append(request);
    const auto original = login;
    const auto prefix = InspectLoginPrefix(login, 898);
    require(prefix.status == LoginFrameStatus::Ready && prefix.protocol_offset == 1 &&
            InspectLoginPrefix(login, 819).status == LoginFrameStatus::Invalid &&
            InspectLoginPrefix(login, 897).status == LoginFrameStatus::Invalid &&
            InspectLoginPrefix(std::string_view(login).substr(0, login.size() - 1), 898).status == LoginFrameStatus::Invalid,
            "898 login must match the negotiated protocol and exact request size");
    SharedWriteLoginProtocolVersion(login, prefix, ProtocolRegistry::kCanonicalProtocol);
    require(login.front() == original.front() && login.substr(5) == original.substr(5) &&
            InspectLoginPrefix(login, ProtocolRegistry::kCanonicalProtocol).status == LoginFrameStatus::Ready,
            "898 login changed bytes outside the outer protocol number");
}

// A canonical 2225 body with distinct telemetry IDs, vanilla settings,
// negative spawn Y and nontrivial integer, boolean and float game rules.
const std::string kStartGame = hex(
    "5e3000000000000000000000000000000000000000000000000000000000000000000000000000007f0000000000"
    "00000000000000000000000000000000000000000307696e74656765720002ffffffff07626f6f6c65616e000101"
    "05666c6f617400030000003f00000000000000030000000000000000000000000000012a00000000000000000000"
    "000000000000066f7261636c65000000000000000000000000000000000007312e32362e34300a000040e2010000"
    "000000000000000000000000000000000000000101000006736572766572087363656e6172696f05776f726c6405"
    "6f776e6572");
const std::string kTelemetry = hex("0673657276657205776f726c64087363656e6172696f056f776e6572");
constexpr std::size_t kForceExperimentsOffset = 0x8b;

void checkStartGame(int protocol) {
    detail::P975StartGameSourceView view{};
    require(detail::ReadP975StartGameSource(kStartGame, view) == Status::Converted, "bad Wave 1 StartGame fixture");
    P975StartGameSourceMetadata metadata;
    std::string output;
    require(ConvertP2225VanillaStartGameToP121(kStartGame, output, metadata, protocol) == Status::Converted &&
            metadata.hashes && metadata.client_generation && metadata.checksum == 123456 &&
            metadata.base_game_version == "*", "Wave 1 StartGame did not convert");
    const auto idOffset = output.find(kTelemetry);
    require(idOffset != std::string::npos && output.substr(idOffset + kTelemetry.size(), 7) == "\x06oracle"s &&
            output.find(hex("c0ffffff0f")) != std::string::npos, "Wave 1 StartGame settings or spawn Y differ");
    const auto integerRule = "\x07integer\0\x02"s + hex("ffffffff0f") + "\x07" "boolean"s;
    require(output.find(integerRule) != std::string::npos, "Wave 1 game rule integer used the wrong width");
    require(output.ends_with(std::string(24, '\0') +
              (protocol == 898 ? hex("000100") : hex("00010000"))),
            "Wave 1 StartGame hash mode, death flag or checksum sentinel differs");
    const auto expected = output;
    for (const auto value : {false, true}) {
        auto experiments = kStartGame;
        const auto encoded = value ? hex("0101") : hex("0100");
        experiments.replace(kForceExperimentsOffset, 1, encoded);
        require(ConvertP2225VanillaStartGameToP121(experiments, output, metadata, protocol) == Status::Converted,
                "Wave 1 StartGame rejected an explicit experimental gameplay flag");
        auto withForceFlag = expected;
        withForceFlag.replace(idOffset - 3, 1, protocol <= 844 ? encoded : encoded.substr(1));
        require(output == withForceFlag, "Wave 1 experimental gameplay flag has the wrong layout");
    }
    auto sequential = kStartGame;
    sequential[view.client_generation_offset + 1] = '\0';
    output = expected;
    require(ConvertP2225VanillaStartGameToP121(sequential, output, metadata, protocol) ==
            Status::UnsupportedPalette && output == expected, "Wave 1 allowed a non-hashed source palette");
    for (std::size_t end = 0; end < kStartGame.size(); ++end)
        require(ConvertP2225VanillaStartGameToP121(std::string_view(kStartGame).substr(0, end),
                    output, metadata, protocol) == Status::InvalidCanonicalBody &&
                output == expected, "Wave 1 StartGame accepted a truncated body or changed output");
    require(ConvertP2225VanillaStartGameToP121(kStartGame + '\0', output, metadata, protocol) ==
            Status::InvalidCanonicalBody && output == expected, "Wave 1 StartGame accepted trailing bytes");
}

void checkDirectories(int protocol) {
    // Required, 1 resource pack (three strings), game version, zero experiments,
    // experiments previously toggled, include editor packs.
    const auto stack = "\x01\x01\x02id\x03" "1.0\0\x01*"s + std::string(6, '\0');
    const auto target = protocol == 898 ? stack : "\x01\0"s + stack.substr(1);
    auto output = stack;
    using Pack = ResourcePackConversionStatus;
    require(ConvertP2225ResourcePackStackToP121(protocol, output, output) == Pack::Converted &&
            output == target, "Wave 1 behavior pack count was not projected");
    require(ConvertP2225ResourcePackStackToP121(protocol, stack + '\0', output) == Pack::InvalidBody &&
            output == target, "Wave 1 pack stack accepted a trailing byte");
    const auto emptyInfo = std::string(22, '\0');
    require(ConvertP2225ResourcePacksInfoToP975(emptyInfo, output) == Pack::Converted &&
            output == std::string(23, '\0'), "Wave 1 pack info needs a 16-bit count");

    const auto biome = hex("0100000100" "0000803f0000003f0000803e0000004000004040"
                           "12345678010000" "0106706c61696e73");
    auto projected = biome;
    if (protocol == 827) projected.replace(13, 4, 16, '\0');
    using Biome = P944BiomeStatus;
    require(ConvertP2225ServerBiomesToP121(protocol, biome, output) == Biome::Converted &&
            output == projected, "Wave 1 non-generating biome fields differ");
    auto withGeneration = biome;
    withGeneration[31] = '\1';
    require(ConvertP2225ServerBiomesToP121(protocol, withGeneration, output) == Biome::UnsupportedGeneration &&
            output == projected, "Wave 1 biome generation must remain unprojected");
    require(ConvertP2225ServerBiomesToP121(protocol, biome + '\0', output) == Biome::Malformed &&
            output == projected, "Wave 1 biome accepted trailing data");
}

void checkGameplay(int protocol) {
    const auto nativeChat = hex("0001010161026869000000");
    std::string target, roundtrip;
    require(ConvertP2225TextToP121(protocol, nativeChat, target), "Wave 1 chat output failed");
    if (protocol == 898) {
        require(target == hex("0001046368617407776869737065720c616e6e6f756e63656d656e74010161026869000000"),
                "898 authored chat form is missing its inline names");
    } else {
        require(target == hex("01000161026869000000"), "old chat did not restore leading type and filter string");
    }
    require(ConvertP121TextToP2225(protocol, target, roundtrip) && roundtrip == nativeChat,
            "Wave 1 chat roundtrip failed");
    require(!ConvertP121TextToP2225(protocol, std::string_view(target).substr(0, target.size() - 1), roundtrip) &&
            roundtrip == nativeChat, "truncated chat replaced output");

    if (protocol < 898) {
        require(ConvertP121InteractToP2225(hex("0600"), target, 9) && target == hex("060000"),
                "old inventory action must gain an absent position");
        require(!ConvertP121InteractToP2225(hex("060000"), target, 9) && target == hex("060000"),
                "legacy inventory action accepted trailing bytes");
        const auto hover = hex("0401") + std::string(12, '\0');
        require(ConvertP121InteractToP2225(hover, target, 9) && target == hex("040101") + std::string(12, '\0'),
                "old entity mouse-over lost its position");
        auto command = hex("052f68656c7000") + std::string(19, '\0');
        require(ConvertP121CommandRequestToP2225(command, target) &&
                ReadP2225PlayerCommandVersion(target) == "latest", "old player command did not become a native request");
        command[6] = '\3';
        require(!ConvertP121CommandRequestToP2225(command, target), "non-player command origin was admitted");
        const auto output = hex("06706c61796572") + std::string(25, '\0') +
            hex("09616c6c6f75747075740100000001026f6b010000");
        require(ConvertP2225CommandOutputToP121(output, target) &&
                target == std::string(18, '\0') + hex("03010101026f6b00"),
                "old command result must place success before the message");

        const auto oldAnimation = hex("0209") + std::string(protocol >= 859 ? 4 : 0, '\0');
        require(ConvertP121AnimateToP2225(protocol, oldAnimation, target, 9) && target == hex("0109000000000000") &&
                ConvertP2225AnimateToP121(protocol, target, roundtrip) && roundtrip == oldAnimation,
                "old animation did not roundtrip");
        require(!ConvertP121AnimateToP2225(protocol, oldAnimation, target, 8), "animation claimed another player");
        const auto effect = hex("010102000128ac0200");
        const auto expectedEffect = protocol < 748 ? hex("0101020001282c01000000000000") : hex("010102000128ac02");
        require(ConvertP2225MobEffectToP121(protocol, effect, target) && target == expectedEffect,
                "legacy effect tick encoding or ambient flag is incorrect");
        require(!ConvertP2225MobEffectToP121(protocol, effect.substr(0, effect.size() - 1), target) &&
                    target == expectedEffect, "truncated effect changed output");
    }

    require(BuildP121ActorDirectory(protocol, target), "Wave 1 actor directory projection failed");
    detail::PacketCursor directory(target);
    require(detail::ReadNetworkNbtCompound(directory) && directory.finished(),
            "Wave 1 actor directory contains invalid NBT");
    require((target.find("minecraft:copper_golem") != std::string::npos) == (protocol >= 844) &&
            IsP121VanillaActor(protocol, "minecraft:copper_golem") == (protocol >= 844) &&
            IsP121VanillaActor(protocol, "minecraft:happy_ghast") == (protocol >= 818) &&
            IsP121VanillaActor(protocol, "minecraft:parched") == (protocol == 898),
            "Wave 1 advertised unsupported actor names");
    require(ConvertP2225ActorToP944<Legacy924Or944::P924>(
                13, fixtures::kChestMinecartAddActor, target, nullptr, protocol) ==
                P2225ActorDataConversionStatus::Converted &&
            target.size() < fixtures::kChestMinecartAddActor.size(),
            "unsupported actor metadata prevented a vanilla entity spawn");

    // Take one item from combined inventory slot zero (stack ID 7) to hotbar slot one.
    const auto take = hex("930101010100010c00000e1c0001000000000000");
    const auto native = hex("93010101010000010c0000070000001c0001000000000000000000");
    using Stack = ItemStackRequestConversionStatus;
    const auto project = SelectLegacyBlockProjector(protocol);
    require(convertP1001ItemStackRequestFrameToP2225(take, target, nullptr, {}, project, 63) ==
                Stack::Converted && target == native,
            "Wave 1 stack request changed the request ID, slot, or stack identity");
    require(convertP1001ItemStackRequestFrameToP2225(
                std::string_view(take).substr(0, take.size() - 1), target, nullptr, {}, project, 63) == Stack::Malformed &&
            target == native, "truncated Wave 1 stack request changed output");
}

void checkP898EquipmentSlot() {
    using Inventory = P944InventoryStatus;
    std::string out;
    const auto convert = [&](std::string_view body, int protocol = 898) {
        return ConvertP2225InventorySlotToP944(body, out, nullptr, Legacy924Or944::P924, protocol);
    };
    const std::string air(8, '\0');
    const auto clear = hex("02000000") + air;
    require(convert(clear) == Inventory::Converted && out == hex("020000000000"),
            "898 missing container did not match the horse window's empty slot");
    require(convert(hex("64010000") + air) == Inventory::Converted && out == hex("640100000000"),
            "898 equipment delta changed the window or slot");
    require(convert(hex("0200011b0000") + air) == Inventory::Converted && out == hex("02001b000000"),
            "898 discarded an explicit horse equipment container");
    const auto prior = out;
    require(convert(clear, 860) == Inventory::Unsupported && convert(hex("65000000") + air) == Inventory::Unsupported &&
            convert(hex("02000001") + air + air) == Inventory::Unsupported && out == prior,
            "898 equipment fallback crossed a protocol, window or storage boundary");
    const auto saddle = hex("0200000076010100000108000a00000000000000000000");
    require(convert(saddle) == Inventory::Unsupported && out == prior,
            "898 missing container bypassed item binding");
    for (std::size_t end = 0; end < saddle.size(); ++end)
        require(convert(std::string_view(saddle).substr(0, end)) == Inventory::Malformed && out == prior,
                "898 accepted a truncated saddle update");
    require(convert(clear + '\0') == Inventory::Malformed && convert(hex("02000200") + air) == Inventory::Malformed &&
            out == prior, "898 accepted a malformed slot update");
}

void checkLegacyPlayerRequests() {
    using Route = P975ClientRoute;
    std::string translated;
    using namespace std::string_view_literals;
    require(ConvertLegacyPlayerRequest(819, 97, "\3\2\5\6"sv, translated) &&
            translated == "\4\3\12\14"sv, "legacy book swap orders slot before action");
    require(ConvertLegacyPlayerRequest(924, 125, "\1\2\0\377\377\377\377\17\0"sv, translated) &&
            translated == "\1\2\0\1\0"sv, "lectern translates negative Y");
    require(ConvertLegacyPlayerRequest(844, 185, "\0\0\0\0\0\0\0\0\2\1\0"sv, translated) &&
            translated == "\0\0\0\0\0\0\0\0\4\1\0"sv, "legacy permission enum is unsigned");
    require(!ConvertLegacyPlayerRequest(819, 97, "\3\2\1"sv, translated), "reject incomplete book swap");
    // Exercise the same projection + native policy pair that gates the legacy ingress dispatcher.
    const auto accepted = [&](int protocol, std::uint32_t id, std::string_view input, std::string_view expected) {
        std::string frame;
        wire::appendVarUInt32(frame, id);
        frame.append(input);
        return ConvertLegacyPlayerRequest(protocol, id, input, translated) && translated == expected &&
               ValidateP1001GameplayRequest(id, frame, translated, 9) &&
               !ValidateP1001GameplayRequest(id, frame, translated, 0) &&
               !ValidateP1001GameplayRequest(id, frame, translated + '\0', 9);
    };
    const auto actorPick = "\x12\0\0\0\0\0\0\0\11\1"sv;
    const auto mapInfo = "\2\1\0\0\0\xdd\xcc\xbb\xaa\xff\x3f"sv;
    const auto ability = "\4\1\1\0\0\0\0"sv;
    require(accepted(819, 35, actorPick, actorPick) && accepted(844, 68, mapInfo, mapInfo) &&
            accepted(898, 184, ability, ability), "shared actor, map and ability requests require exact bound bodies");
    const auto deletePage = "\4\2\x80\x01"sv;
    const auto lectern = "\1\2\0\1\0"sv;
    const auto permissions = "\0\0\0\0\0\0\0\0\4\1\0"sv;
    require(accepted(898, 97, "\2\2\100"sv, deletePage) && accepted(924, 97, deletePage, deletePage) &&
            accepted(924, 125, "\1\2\0\377\377\377\377\17\0"sv, lectern) && accepted(944, 125, lectern, lectern) &&
            accepted(844, 185, "\0\0\0\0\0\0\0\0\2\1\0"sv, permissions) &&
            accepted(859, 185, permissions, permissions), "legacy layout cutovers must not double-convert native fields");
    for (const auto protocol : kP121SupportedProtocols)
        for (auto id : {34, 35, 68, 97, 125, 184, 185})
            require(ClassifyP121ClientPacket(protocol, id) == Route::World,
                    "legacy player requests must require a world session");
    require(ClassifyP975ClientPacket(34) == Route::World && ClassifyP121ClientPacket(898, 35) == Route::World &&
            ClassifyP121ClientPacket(898, 8) == Route::Bootstrap && ClassifyP121ClientPacket(776, 323) == Route::Discard,
            "block picking changed an unrelated packet route");

    const auto valid = [](std::string_view body, std::uint64_t runtime = 9) {
        const auto frame = std::string(1, '\x22').append(body);
        return ValidateP1001GameplayRequest(34, frame, body, runtime);
    };
    // Signed XYZ (-65, -64, 320), include NBT, final native byte outside the hotbar index range.
    const auto pick = hex("81017f800501ff");
    require(valid(pick) && valid(hex("0000000009")) && !valid(pick, 0),
            "898 block picking lost a valid request or accepted an unbound player");
    for (std::size_t end = 0; end < pick.size(); ++end)
        require(!valid(std::string_view(pick).substr(0, end)), "898 block pick accepted a truncated body");
    require(!valid(pick + '\0') && !valid(hex("81017f800502ff")) && !valid(hex("00ffffffff10000009")),
            "898 block pick accepted trailing data, an invalid boolean or an overflowing coordinate");
}

void checkBlockUpdate(int protocol) {
    constexpr std::uint32_t air = 0xdbf44120U;
    auto block = hex("020704");  // Block (1, -4, 2); its Y is unsigned in all five target codecs.
    wire::appendVarUInt32(block, air);
    block += hex("000000");
    const auto native = hex("04010601") + block + '\0';  // Center (2, -1, 3), one update on the first layer.
    auto expected = (protocol <= 844 ? hex("04010601") : hex("04ffffffff0f0601")) + hex("02fcffffff0f04");
    wire::appendVarUInt32(expected, air);
    expected += std::string(4, '\0');
    using Chunk = P2225ChunkConversionStatus;
    std::string target;
    require(ConvertP2225BlockUpdateToP121(protocol, 172, native, target) == Chunk::Converted &&
            target == expected, "Wave 1 bulk block update used the wrong center or block coordinate layout");
    require(ConvertP2225BlockUpdateToP121(protocol, 172, std::string_view(native).substr(0, native.size() - 1),
                target) == Chunk::Malformed && target == expected,
            "truncated bulk block update changed output");
}

void checkTerrainDelta(int protocol) {
    const auto* delta = detail::FindP121RegistryDelta(protocol);
    unsigned displayOnly = 0;
    for (const auto& row : detail::kP944BlockProjectionRows) {
        const auto terrain = ProjectP2225TerrainToP121(row.source, *delta);
        const auto exact = SelectLegacyBlockProjector(protocol)(row.source);
        require(terrain && !std::binary_search(delta->removedBlocks.begin(), delta->removedBlocks.end(), *terrain),
                "early P121 terrain emitted a removed block state");
        if (exact) require(terrain == exact, "early P121 display replaced an exact projection");
        else ++displayOnly;
    }
    require(displayOnly > 0, "early P121 cannot fall back to the untouched 924 palette");
}

void checkWave2Wire() {
    // Uncached all-air reply with collision and render height maps.
    const auto source = hex("0000") + std::string(12, '\0') + hex("0100000006000300020000");
    const auto single = hex("000000000001000000000000060003");
    const auto dual = single + '\2';
    using Chunk = P2225ChunkConversionStatus;
    std::string output;
    for (int protocol : {776, 786, 800, 818, 819}) {
        const auto& expected = protocol < 818 ? single : dual;
        require(ConvertP2225SubChunkToP121(protocol, source, output) == Chunk::Converted && output == expected,
                "Wave 2 subchunk height-map count differs");
        require(ConvertP2225SubChunkToP121(protocol, source + '\0', output) == Chunk::Malformed && output == expected,
                "trailing subchunk bytes changed the output");
    }

    const auto correction = std::string(1 + 8 * sizeof(float), '\0') + hex("010000803f0113");
    const auto playerCorrection = std::string(1 + 6 * sizeof(float), '\0') + hex("0113");
    require(ConvertP2225MoveCorrectionToEarlyP121(correction, output) && output == playerCorrection,
            "player prediction retained vehicle fields");
    auto vehicle = correction;
    vehicle.front() = '\1';
    require(ConvertP2225MoveCorrectionToEarlyP121(vehicle, output) && output == vehicle,
            "vehicle prediction lost rotation data");
    require(!ConvertP2225MoveCorrectionToEarlyP121(vehicle.substr(0, vehicle.size() - 1), output) && output == vehicle,
            "truncated prediction changed the output");

    require(ConvertEarlyP121InventoryOptionsToP2225(hex("0603010302"), output) && output == hex("0c06010604") &&
            ConvertP2225InventoryOptionsToEarlyP121(output, output) && output == hex("0603010302") &&
            !ConvertEarlyP121InventoryOptionsToP2225(hex("0703010302"), output) && output == hex("0603010302"),
            "Wave 2 inventory options changed settings or admitted an out-of-range tab");

    const auto sound = "\x13record.lava_chicken"s + std::string(16, '\0') + std::string(8, '\x64') + '\0';
    using Sound = SoundConversionStatus;
    auto oldSound = hex("b104") + std::string(16, '\0') + std::string(8, '\x64');
    require(ProjectP2225LevelSoundToP944(sound, output, 819) && output == oldSound &&
            ConvertLegacyLevelSoundToP2225(819, '\x7b' + oldSound, output) == Sound::Converted &&
            output == '\x7b' + sound && !LegacyLevelSoundId(819, 561) && !LegacyLevelSoundId(818, 562),
            "819 used the wrong sound ID for lava chicken");
    const auto hit = "\x03hit"s + std::string(12, '\0') + "\1\0\0\0"s + std::string(9, '\0');
    oldSound = "\1"s + std::string(12, '\0') + "\1\0\0\0"s;
    require(ProjectP2225LevelSoundToP944(hit, output, 776) && output == oldSound &&
            ConvertLegacyLevelSoundToP2225(776, '\x7b' + oldSound, output) == Sound::Converted &&
            output == '\x7b' + hit,
            "776 sound must not include the newer entity ID");
    require(IsUnavailableEarlyP121Packet(776, 323) && IsUnavailableEarlyP121Packet(786, 326) &&
            IsUnavailableEarlyP121Packet(800, 328) && !IsUnavailableEarlyP121Packet(818, 328) &&
            IsUnavailableEarlyP121Packet(819, 341) && !IsUnavailableEarlyP121Packet(827, 328),
            "Wave 2 packet availability crossed a codec boundary");
}
} // namespace

void runP121CodecTests() {
    checkP898LoginFrame();
    checkP898EquipmentSlot();
    checkLegacyPlayerRequests();
    for (const auto protocol : kP121SupportedProtocols) {
        require(P121NeedsInitialLoadingEnd(protocol) == (protocol <= 686),
                "native loading completion crossed the old client boundary");
    }
    P121InitialLoading loading;
    require(!loading.pendingEnd(), "a new connection cannot complete loading");
    loading.confirmRespawn();
    require(!loading.pendingEnd(), "respawn alone cannot complete initial loading");
    loading.confirmInitialization();
    require(loading.pendingEnd(), "both legacy confirmations must enable loading completion");
    BootstrapControlFrame completion;
    require(InspectBootstrapControlFrame(kP2225InitialLoadingEndFrame, completion) == BootstrapControlStatus::kValidated &&
                completion.header == 312 && completion.loading_screen_type == 2 && !completion.loading_screen_id,
            "implicit completion must use the native initial loading End frame");
    loading.finish();
    loading.confirmRespawn();
    loading.confirmInitialization();
    require(!loading.pendingEnd() && !P121InitialLoading{}.pendingEnd(),
            "initial completion must be at most once per connection");
    const auto spawnInNether = hex("02") + std::string(12, '\0') + hex("01");
    std::string dimension;
    require(ConvertP2225ChangeDimensionToP686(spawnInNether + hex("0104030201"), dimension) &&
                dimension == spawnInNether &&
            ConvertP2225ChangeDimensionToP686(spawnInNether + hex("00"), dimension) && dimension == spawnInNether,
            "old dimension packet retained the optional loading-screen field");
    require(!ConvertP2225ChangeDimensionToP686(spawnInNether + hex("01040302"), dimension) &&
                dimension == spawnInNether, "truncated loading-screen field changed output");
    const ProtocolRegistry registry;
    for (const auto& release : kP121Releases) {
        const auto descriptor = registry.find(release.protocol);
        require(descriptor && descriptor->gameVersion == release.gameVersion && !descriptor->enabled,
                "1.21 protocol should be recognized separately from native routing");
    }
    require(!registry.isKnown(897), "a preview codec was advertised as a stable release");
    for (const auto protocol : kP121SupportedProtocols) {
        require(detail::FindP121RegistryDelta(protocol) != nullptr, "P121 registry delta missing");
        require(UsesLegacyWorldIdentity(protocol) && OwnsLatestIngress(protocol, LatestLoginState::Forwarded) &&
                !OwnsLatestIngress(protocol, LatestLoginState::None), "P121 ingress escaped generation ownership");
        if (protocol >= 827) {
            checkStartGame(protocol);
            checkDirectories(protocol);
        }
        checkGameplay(protocol);
        checkBlockUpdate(protocol);
        if (protocol <= 827) checkTerrainDelta(protocol);
    }
    checkWave2Wire();
    P975StartGameSourceMetadata metadata;
    std::string output;
    require(ConvertP2225GameRulesToEarlyP121(hex("010472756c650002e8030000"), output) &&
            output == hex("010472756c650002e807"), "early P121 dynamic game rule integer did not become varuint");
    output.clear();
    require(ConvertP2225VanillaStartGameToP121(kStartGame, output, metadata, 766) == Status::UnsupportedWorld &&
            output.empty() && UsesLegacyWorldIdentity(766) && detail::FindP121RegistryDelta(766) != nullptr &&
            detail::FindP121RegistryDelta(859)->changedItemIds.data() ==
                detail::FindP121RegistryDelta(860)->changedItemIds.data(),
            "P121 must require the embedded registry and share identical registry delta data");
    require(IsUnavailableEarlyP121Packet(685, 310) && !IsUnavailableEarlyP121Packet(686, 310) &&
            IsUnavailableEarlyP121Packet(686, 312) && !IsUnavailableEarlyP121Packet(712, 312) &&
            IsUnavailableEarlyP121Packet(748, 321) && !IsUnavailableEarlyP121Packet(776, 321),
            "P121 packet availability crossed a release boundary");
    require(!LegacyLevelSoundId(685, 510) && LegacyLevelSoundId(712, 510) == 510 &&
            !LegacyLevelSoundId(729, 532) && LegacyLevelSoundId(766, 532) == 532,
            "P121 assigned a sound ID in a historical enum gap");
}

} // namespace magicstar::tests
