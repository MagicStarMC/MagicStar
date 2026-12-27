#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"
#include "MagicStar/PacketAdapters/P121/P121Camera.h"
#include "MagicStar/PacketAdapters/P121/Data/P121RegistryDelta.h"
#include "MagicStar/PacketAdapters/P121/P121ActorDirectory.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/PacketAdapters/Common/LegacyInitialLoading.h"
#include "MagicStar/PacketAdapters/Common/LoginFrame.h"
#include "MagicStar/PacketAdapters/Common/StartGameSnapshot.h"
#include "MagicStar/PacketAdapters/P1001/P1001Ingress.h"
#include "MagicStar/PacketAdapters/P1001/P1001ItemStackRequest.h"
#include "MagicStar/PacketAdapters/P944/P944Actor.h"
#include "MagicStar/PacketAdapters/P944/P944ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P944/P944Gameplay.h"
#include "MagicStar/PacketAdapters/P944/P944Inventory.h"
#include "MagicStar/PacketAdapters/P944/P944Registry.h"
#include "MagicStar/PacketAdapters/P975/P975Camera.h"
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

void checkLegacySwingHands() {
    using Animation = AnimateConversionStatus;
    for (const auto& body : {hex("01090000000000"), hex("0182010000803f01077573656974656d")}) {
        std::string output = "unchanged";
        for (char hand : {'\0', '\1'}) {
            require(ProjectP2225LegacyAnimate(body + hand, output) == Animation::Converted && output == body,
                    "valid swing hand changed the legacy payload");
        }
        output = "unchanged";
        require(ProjectP2225LegacyAnimate(body + '\2', output) == Animation::Unsupported &&
                ProjectP2225LegacyAnimate(body + "\1\0"s, output) == Animation::Malformed &&
                output == "unchanged", "invalid swing hand or suffix changed output");
        for (std::size_t size = 0; size <= body.size(); ++size)
            require(ProjectP2225LegacyAnimate(std::string_view(body).substr(0, size), output) == Animation::Malformed &&
                    output == "unchanged", "truncated swing was published");
    }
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
    for (char operation : {1, 2, 3}) {
        auto effect = hex("010148010101ac0201");
        effect[1] = operation;
        auto expected = protocol < 748 ? hex("0101480101012c01000000000000") : hex("010148010101ac02");
        if (protocol == 898) expected.push_back('\1');
        expected[1] = operation;
        require(ConvertP2225MobEffectToP121(protocol, effect, target) && target == expected,
                "shared effect must preserve operation, negative fields, tick and applicable ambient flag");
        effect[2] = 74;
        if (protocol < 898) {
            require(!ConvertP2225MobEffectToP121(protocol, effect, target) && target == expected,
                    "Breath of the Nautilus must not be sent before 898");
        } else {
            expected = effect;
            target = effect;
            require(ConvertP2225MobEffectToP121(protocol, target, target) && target == expected,
                    "898 must retain the effect and ambient flag when projecting in place");
        }
        for (char wireId : {0, 1, 76}) {
            effect[2] = wireId;
            require(!ConvertP2225MobEffectToP121(protocol, effect, target) && target == expected,
                    "zero, negative and future effects must leave the previous frame intact");
        }
    }
    for (auto const& invalid : {hex("010448010101ac0201"), hex("010148010201ac0201"),
                                hex("010148010101ac0202"), hex("010148010101ac020100")}) {
        const auto previous = target;
        require(!ConvertP2225MobEffectToP121(protocol, invalid, target) && target == previous,
                "reject invalid operations, booleans and trailing bytes before changing the effect");
    }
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
        require(!ConvertP121InteractToP2225(hex("060a"), target, 9) && target == hex("060000"),
                "legacy inventory action named another player");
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
        const auto swing = hex("0109000000000108") + "interact" + '\0';
        require(IsP121SelfInteractionSwing(swing, 9) && !IsP121SelfInteractionSwing(swing, 8) &&
                !IsP121SelfInteractionSwing(hex("0109000000000106") + "attack" + '\0', 9) &&
                !IsP121SelfInteractionSwing(swing + '\0', 9), "interaction swing must be recipient-specific");
        require(ConvertP121AnimateToP2225(protocol, oldAnimation, target, 9) && target == hex("0109000000000000") &&
                ConvertP2225AnimateToP121(protocol, target, roundtrip) && roundtrip == oldAnimation,
                "old animation did not roundtrip");
        require(ConvertP2225AnimateToP121(protocol, hex("0109000000000001"), roundtrip) &&
                roundtrip == oldAnimation, "old clients must show the same swing for either hand");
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
    for (int protocol : {729, 748, 766, 776, 786, 800, 818, 819, 827, 844, 859, 860, 898, 924, 944}) {
        const auto inventory = hex("00060000") + air;
        require(convert(inventory, protocol) == Inventory::Converted && out == hex("000600000000"),
                "unnamed player slot did not preserve hotbar index and empty item");
        const auto previous = out;
        const auto explicitAir = hex("00060001") + air + air;
        require(convert(explicitAir, protocol) == Inventory::Converted && out == previous,
                "explicit empty storage changed the player slot or item");
        auto stored = explicitAir;
        stored[4] = stored[6] = 1;
        require(convert(stored, protocol) == Inventory::Unsupported &&
                convert(explicitAir.substr(0, explicitAir.size() - 1), protocol) == Inventory::Malformed &&
                convert(explicitAir + '\0', protocol) == Inventory::Malformed &&
                convert(hex("77060000") + air, protocol) == Inventory::Unsupported &&
                convert(inventory + '\0', protocol) == Inventory::Malformed &&
                convert(inventory.substr(0, inventory.size() - 1), protocol) == Inventory::Malformed &&
                out == previous, "player slot fallback crossed a window, storage or framing boundary");
    }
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

void checkLegacyArmorDamage() {
    // Boots -1, helmet 128, body 2. Preserve order for lists, sort for masks.
    const auto body = hex("0306ffff008000080200");
    for (int protocol : kP121SupportedProtocols) {
        std::string out = "unchanged";
        if (protocol > 844) {
            require(!ConvertP2225ArmorDamageToP121(protocol, body, out) && out == "unchanged" &&
                    ValidateP975NativeGameplayBody(149, body), "native armor route changed");
            continue;
        }
        const auto expected = hex(protocol == 844 ? "0303ffff008000040200" :
                                  protocol <= 686 ? "09800201" : "1980020104");
        require(ConvertP2225ArmorDamageToP121(protocol, body, out) && out == expected, "wrong armor damage layout");
        for (std::size_t end = 0; end < body.size(); ++end)
            require(!ConvertP2225ArmorDamageToP121(protocol, std::string_view(body).substr(0, end), out) &&
                    out == expected, "truncated armor damage overwrote output");
        for (const auto& invalid : {body + '\0', hex("01010000"), hex("010a0000"), hex("ff80808010")})
            require(!ConvertP2225ArmorDamageToP121(protocol, invalid, out) && out == expected, "invalid armor update");
        if (protocol < 844)
            require(!ConvertP2225ArmorDamageToP121(protocol, hex("02000000000100"), out) && out == expected,
                    "duplicate armor slot silently overwritten");
        require(ConvertP2225ArmorDamageToP121(protocol, hex("00"), out) && out == hex("00"), "empty armor update");
    }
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
    std::string state;
    wire::appendVarUInt32(state, air);
    const auto falling = state + hex("03818080801001"); // Flags, 64-bit actor, transition.
    const auto extra = state + hex("020000");
    const auto layers = hex("01020704") + falling + hex("0102800104") + extra;
    const auto oldLayers = hex("0102fcffffff0f04") + falling + hex("01024004") + extra;
    using Chunk = P2225ChunkConversionStatus;
    std::string target;
    for (int y : {-64, -4, -1, 0, 1, 64, 127, 128, 319}) {
        detail::StartGameWriter base, oldBase;
        base.varSigned32(2); base.varSigned32(y); base.varSigned32(3);
        oldBase.varSigned32(2); oldBase.varUInt32(static_cast<std::uint32_t>(y)); oldBase.varSigned32(3);
        const auto native = base.bytes + layers;
        const auto expected = oldBase.bytes + oldLayers;
        target = native;
        require(ConvertP2225BlockUpdateToP121(protocol, 172, target, target) == Chunk::Converted &&
                target == expected, "both layers and the base need the same network Y encoding");
        require(ConvertP2225BlockUpdateToP121(protocol, 172, native + '\0', target) == Chunk::Malformed &&
                target == expected, "unexpected fields after the extra layer changed output");
        for (std::size_t length = 0; length < native.size(); ++length)
            require(ConvertP2225BlockUpdateToP121(protocol, 172, std::string_view(native).substr(0, length),
                        target) == Chunk::Malformed && target == expected,
                    "truncated bulk block update changed output");
        for (auto id : {21, 110}) {
            const auto suffix = state + (id == 21 ? hex("0301") : hex("0301818080801001"));
            require(ConvertP2225BlockUpdateToP121(protocol, id, base.bytes + suffix, target) == Chunk::Converted &&
                    target == oldBase.bytes + suffix, "single update changed Y or its synchronization fields");
        }
    }
}

void checkTerrainDelta(int protocol) {
    const auto* delta = detail::FindP121RegistryDelta(protocol);
    if (protocol >= 712 && protocol <= 766) {
        const auto strict = SelectLegacyBlockProjector(protocol);
        require(strict(650702320U) == 2087247240U && strict(2421924416U) == 333008766U,
                "door and gate direction must survive the early 1.21 conversion");
        require((strict(421914268U) == 925576807U) == (protocol == 712),
                "brick wall used a state from the wrong palette");
        for (const auto& entry : detail::kP685Exact)
            if (std::binary_search(delta->addedBlocks.begin(), delta->addedBlocks.end(), entry.targetHash))
                require(strict(entry.baseHash) == entry.targetHash, "shared old state lost during projection");
    }
    if (protocol == 685 || protocol == 686) {
        const auto strict = SelectLegacyBlockProjector(protocol);
        require(strict(650702320U) == 2087247240U && strict(2421924416U) == 333008766U &&
                strict(421914268U) == 925576807U, "685 door, gate or brick wall lost its old state");
        require(!strict(2202755068U) && ProjectP2225TerrainToP121(2202755068U, *delta) == 0xdbf44120U,
                "leaf litter must be air only for terrain");
        require(strict(0x80310e21U) == 0x80310e21U, "native stone changed");
        for (const auto& entry : detail::kP685Exact)
            require(strict(entry.baseHash) == entry.targetHash, "685 exact state lost during projection");
    }
    unsigned displayOnly = 0;
    for (const auto& row : detail::kP944BlockProjectionRows) {
        const auto terrain = ProjectP2225TerrainToP121(row.source, *delta);
        if (protocol == 685 || protocol == 686)
            require(terrain != 0x80310e21U || row.source == 0x80310e21U, "unexpected stone fallback");
        const auto exact = SelectLegacyBlockProjector(protocol)(row.source);
        require(terrain && !std::binary_search(delta->removedBlocks.begin(), delta->removedBlocks.end(), *terrain),
                "early P121 terrain emitted a removed block state");
        if (exact) require(terrain == exact, "early P121 display replaced an exact projection");
        else ++displayOnly;
    }
    require(displayOnly > 0, "early P121 cannot fall back to the untouched 924 palette");
}

void checkCameraPresets() {
    using Result = CameraPresetsStatus;
    const auto prefix = hex("016100010000803f00000000");
    const auto speed = hex("01000000400101");
    const auto limits = hex("010000803f00000040000100");
    const auto tracking = hex("0100004040");
    const auto view = hex("01000080400000a040");
    const auto entity = hex("010000c0400000e04000000041");
    const auto radius = hex("0100001041");
    const auto yaw = hex("01000020410100003041");
    const auto audio = hex("01010100");
    const auto aim = hex("0101017000000100004041");
    const auto control = hex("0102");
    const auto rotation = hex("0000");
    const auto common = prefix + speed + limits + tracking + view + entity + radius + yaw + audio;
    const auto native = common + aim + control + rotation;
    auto source = '\2' + native + native;
    source[native.size() + 2] = 'b';
    const auto align = hex("00");
    const auto check = [&](int protocol, const std::string& entry) {
        std::string output;
        auto second = entry;
        second[1] = 'b';
        require(ConvertP2225CameraPresetsToLegacy(protocol, source, output) == Result::Converted &&
                output == '\2' + entry + second, "legacy camera preset order or boundary changed");
        for (std::size_t i = 0; i < source.size(); ++i) {
            output = "sentinel";
            require(ConvertP2225CameraPresetsToLegacy(protocol, std::string_view(source).substr(0, i), output) ==
                        Result::Malformed && output == "sentinel", "truncated camera preset published");
        }
    };
    for (auto p : {685, 686}) check(p, prefix + audio);
    check(712, prefix + view + radius + audio);
    check(729, prefix + speed + view + entity + radius + audio);
    check(748, prefix + speed + limits + view + entity + radius + audio + align);
    const auto preset766 = prefix + speed + limits + tracking + view + entity + radius + audio + align;
    check(766, preset766 + aim);
    std::string projected766;
    require(ConvertP2225CameraPresetsToLegacy(766, '\1' + common + hex("010001010000") + control + rotation,
                projected766) == Result::Converted &&
            projected766 == '\1' + preset766 + hex("010001010000000000"),
            "766 camera aim-assist mode must occupy four bytes");
    for (auto p : {776, 786}) check(p, common + align + aim);
    check(800, common + align + aim + control);
    for (auto p : {818, 819, 827, 844, 859, 860, 898, 924, 944, 975, 1001}) check(p, common + aim + control);
    auto invalid = source;
    invalid[1 + prefix.size()] = 2;
    std::string output = "sentinel";
    require(ConvertP2225CameraPresetsToLegacy(685, invalid, output) == Result::Malformed &&
            ConvertP2225CameraPresetsToLegacy(685, source + 'x', output) == Result::Malformed &&
            ConvertP2225CameraPresetsToLegacy(799, source, output) == Result::Unsupported &&
            ConvertP2225CameraPresetsToLegacy(685, '\1' + common + aim + control + hex("00010000000000000000"),
                                             output) == Result::Unsupported &&
            output == "sentinel", "omitted or unsupported camera fields escaped validation");
    const auto targetMode = hex("010001010000");
    const auto modeBody = '\1' + common + targetMode + control + rotation;
    for (int protocol : {776, 786, 800, 818, 819, 827, 844, 859, 860}) {
        const auto expected = '\1' + common + (protocol < 818 ? align : ""s) +
            hex("010001010000000000") + (protocol >= 800 ? control : ""s);
        require(ConvertP2225CameraPresetsToLegacy(protocol, modeBody, output) == Result::Converted &&
                output == expected, "legacy int32 aim target mode shifted control scheme");
    }
    require(ConvertP2225CameraSplineToP975(hex("00"), output) == Result::Converted && output == hex("00") &&
            ConvertP2225CameraSplineToP975(hex("0000"), output) == Result::Malformed &&
            ConvertP2225CameraSplineToP975(hex("01"), output) == Result::Malformed && output == hex("00"),
            "truncated spline directories must leave output unchanged");

    const auto select = hex("010100000000000000") + view + entity + hex("010101");
    const auto setOnly = select + std::string(8, '\0');
    const auto withClear = select + hex("0101") + std::string(7, '\0');
    for (auto p : kP121SupportedProtocols) {
        output = "unchanged";
        require(!ConvertLegacyCameraInstruction(p, setOnly, 0, output) &&
                !ConvertLegacyCameraInstruction(p, setOnly, 1, output) && output == "unchanged",
                "Set cannot use an unpublished or out-of-range preset");
        require(ConvertLegacyCameraInstruction(p, setOnly, 2, output) == (p != 712),
                "only known Set layouts may reference the second preset");
        const auto suffix = p < 712 ? 1 : p < 827 ? 3 : p < 859 ? 4 : 7;
        require(ConvertLegacyCameraInstruction(p, withClear, 1, output) &&
                output == hex("000101") + std::string(suffix, '\0'),
                "independent clear survives a directory change");
        auto truncated = withClear.substr(0, withClear.size() - 1);
        output = "unchanged";
        require(!ConvertLegacyCameraInstruction(p, truncated, 2, output) &&
                !ConvertLegacyCameraInstruction(p, withClear + 'x', 2, output) && output == "unchanged",
                "unavailable trailing fields must still validate");
    }
    require(!ConvertLegacyCameraInstruction(823, withClear, 2, output) &&
            ConvertLegacyCameraInstruction(944, withClear, 2, output) && output == withClear,
            "only an exact target layout can receive an instruction");
    const auto fov = std::string(5, '\0') + hex("010000b4420000803f");
    for (const auto& [ease, expected] : {std::pair{"in_quad", 0}, {"spring", 1}, {"in_out_circ", 22}}) {
        const auto sourceFov = fov + char(std::string_view(ease).size()) + ease + hex("01000000");
        require(ConvertLegacyCameraInstruction(827, sourceFov, 0, output) &&
                output == fov + char(expected) + '\1', "FOV clear and duration must survive easing fallback");
    }
}

void checkLegacyBlockSounds(int protocol) {
    using Sound = SoundConversionStatus;
    const auto position = hex("0000803f0000004000004040");
    const auto flags = "\x10minecraft:player\1\0"s;
    const auto actor = protocol <= 776 ? std::string(8, '\0') : hex("0102030405060708");
    const auto native = [&](const std::string& extra) {
        return "\3hit"s + position + extra + flags + actor + '\0';
    };
    const auto legacy = [&](const std::string& extra) {
        return "\1"s + position + extra + flags + (protocol <= 776 ? ""s : actor);
    };
    std::string output;
    const auto roundtrip = [&](const std::string& extra) {
        const auto body = native(extra);
        const auto old = legacy(extra);
        require(ProjectP2225LevelSoundToP944(body, output, protocol) && output == old &&
                ConvertLegacyLevelSoundToP2225(protocol, '\x7b' + old, output) == Sound::Converted &&
                output == '\x7b' + body, "legacy block sound changed its hash, flags or entity ID");
    };
    const auto reject = [&](const std::string& extra) {
        output = "sentinel";
        require(!ProjectP2225LevelSoundToP944(native(extra), output, protocol) &&
                ConvertLegacyLevelSoundToP2225(protocol, '\x7b' + legacy(extra), output) == Sound::Unsupported &&
                output == "sentinel", "unknown or display-only block entered a legacy sound");
    };
    const auto stone = hex("bdc7f7fc0f"); // ZigZag32(0x80310e21).
    for (const auto& extra : {stone, hex("00"), hex("01")}) roundtrip(extra);
    reject(hex("a184929504")); // Unknown hash 0xdeadbeef.
    reject(hex("fefbdc3e"));   // Terrain-only alias 0x03eb9eff.
    const auto introducedIn944 = hex("cdbed4d305");
    if (protocol == 944) roundtrip(introducedIn944);
    else reject(introducedIn944);
    const auto frame = '\x7b' + legacy(stone);
    auto extended = frame + std::string(12, '\0');
    extended[frame.size() + (protocol <= 776 ? 8 : 0)] = '\1';
    output = "sentinel";
    require(ConvertLegacyLevelSoundToP2225(protocol, frame + '\0', output) == Sound::Malformed &&
            ConvertLegacyLevelSoundToP2225(protocol, frame.substr(0, frame.size() - 1), output) == Sound::Malformed &&
            ConvertLegacyLevelSoundToP2225(protocol, extended, output) == Sound::Malformed &&
            !ProjectP2225LevelSoundToP944(native(stone) + '\0', output, protocol) && output == "sentinel",
            "legacy block sound accepted a malformed tail");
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
    for (int protocol : kP121SupportedProtocols) {
        require(ClassifyP121ClientPacket(protocol, 307) == P975ClientRoute::World &&
                ClassifyP121ClientPacket(protocol, 307 | 1024) == P975ClientRoute::Discard,
                "inventory options require the main player");
    }
    // The signed wire layout predates 1.21. A byte conversion would silently
    // double some legal values and reject others, including the Search tab.
    for (char left = 0; left <= 12; left += 2)
        for (char right = 0; right <= 6; right += 2)
            for (char filter = 0; filter <= 1; ++filter)
                for (char inv = 0; inv <= 6; inv += 2)
                    for (char craft = 0; craft <= 6; craft += 2) {
                        const std::string body{left, right, filter, inv, craft};
                        require(ValidateP2168InventoryOptions(body) && ValidateP975NativeGameplayBody(307, body),
                                "legal inventory options rejected");
                    }
    for (auto invalid : {"0c060104", "0c0601040600", "0e06010406", "0c08010406", "0c06020406",
                         "0c06010806", "0c06010408", "0603010302", "0100000000", "8000000000"}) {
        const auto body = hex(invalid);
        require(!ValidateP2168InventoryOptions(body) && !ValidateP975NativeGameplayBody(307, body),
                "malformed inventory options admitted");
    }
    {
        const auto prefix = hex("82010477617665");
        const auto suffix = hex("03313233027063");
        const auto request = prefix + suffix + '\2';
        const auto broadcast = prefix + hex("ac02") + suffix + '\3';
        std::string result;
        require(ConvertP712EmoteToP2225(request, 130, result) && result == prefix + '\0' + suffix + '\2' &&
                ValidateP975PlayerRequest(138, result, 130) && !ValidateP975PlayerRequest(138, result, 129) &&
                !ValidateP975NativeGameplayBody(138, result), "emote request identity or duration changed");
        require(ValidateP975NativeGameplayBody(138, broadcast) && !ValidateP975PlayerRequest(138, broadcast, 130) &&
                ConvertP2225EmoteToP712(broadcast, result) && result == prefix + suffix + '\3',
                "emote broadcast did not strip exactly the duration");
        const auto before = result;
        for (std::size_t size = 0; size < broadcast.size(); ++size)
            require(!ConvertP2225EmoteToP712(broadcast.substr(0, size), result), "truncated emote accepted");
        require(!ConvertP712EmoteToP2225(request, 129, result) &&
                !ConvertP712EmoteToP2225(before, 130, result) &&
                !ConvertP2225EmoteToP712(broadcast + 'x', result) &&
                !ConvertP712EmoteToP2225(prefix + suffix + '\4', 130, result) && result == before,
                "invalid emote changed output");
        for (int protocol : kP121SupportedProtocols)
            require(ClassifyP121ClientPacket(protocol, 138) == P975ClientRoute::World,
                    "emote requires authenticated play");
    }
    checkCameraPresets();
    checkLegacySwingHands();
    checkP898LoginFrame();
    checkP898EquipmentSlot();
    checkLegacyArmorDamage();
    checkLegacyPlayerRequests();
    checkLegacyBlockSounds(924);
    checkLegacyBlockSounds(944);
    for (const auto protocol : kP121SupportedProtocols) {
        checkLegacyBlockSounds(protocol);
        using Route = P975ClientRoute;
        require((protocol > 766 || ClassifyP121ClientPacket(protocol, 156) == Route::SpawnedWorld) &&
                ClassifyP121ClientPacket(protocol, 5) == Route::Bootstrap &&
                ClassifyP121ClientPacket(protocol, 45) == Route::AnnouncedPlayer &&
                ClassifyP121ClientPacket(protocol, 113) == Route::AnnouncedPlayer &&
                ClassifyP121ClientPacket(protocol, 312) ==
                    (protocol <= 686 ? Route::Discard : Route::AnnouncedPlayer) &&
                ClassifyP121ClientPacket(protocol, 31) == Route::World,
                "1.21 controls must not depend on a fully bound player or loosen gameplay");
        require(NeedsLegacyInitialLoadingEnd(protocol) == (protocol <= 686),
                "native loading completion crossed the old client boundary");
    }
    LegacyInitialLoading loading;
    for (const auto protocol : {924, 944, 975}) {
        using Route = P975ClientRoute;
        require(ClassifyP975ClientPacket(protocol, 5) == Route::Bootstrap &&
                ClassifyP975ClientPacket(protocol, 45) == Route::AnnouncedPlayer &&
                ClassifyP975ClientPacket(protocol, 113) == Route::AnnouncedPlayer &&
                ClassifyP975ClientPacket(protocol, 312) == Route::AnnouncedPlayer &&
                ClassifyP975ClientPacket(protocol, 113 | 1024) == Route::Discard &&
                ClassifyP975ClientPacket(protocol, 5 | 1024) == Route::Discard &&
                ClassifyP975ClientPacket(protocol, 144) == Route::World,
                "main connection controls must not include subclients or player input");
    }
    require(ValidatePlayerInteract(hex("060000"), 9) && ValidatePlayerInteract(hex("060900"), 9) &&
            !ValidatePlayerInteract(hex("060a00"), 9) && !ValidatePlayerInteract(hex("060000"), 0) &&
            ValidatePlayerInteract(hex("06810100"), 129) && !ValidatePlayerInteract(hex("06810100"), 1) &&
            !ValidatePlayerInteract(hex("06090000"), 9) && !ValidatePlayerInteract(hex("0609"), 9),
            "inventory target did not match the bound player");
    for (auto action : {"030a01", "040a01", "050a01"}) {
        const auto interact = hex(action) + std::string(12, '\0');
        require(ValidatePlayerInteract(interact, 9) && !ValidatePlayerInteract(interact + '\0', 9),
                "mount, hover or NPC interaction was mistaken for an inventory request");
    }
    require(!loading.pendingEnd(), "a new connection cannot complete loading");
    LegacyInitialLoading retail;
    retail.confirmSpawnInitialization();
    retail.observeNativeInitialization();
    require(retail.pendingEnd(), "685 PlayerSpawn + #113 lost loading completion without #45");
    retail.finish();
    retail.confirmSpawnInitialization();
    retail.confirmRespawn();
    require(!retail.pendingEnd(), "duplicate #113 or later respawn repeated loading completion");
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
    require(!loading.pendingEnd() && !LegacyInitialLoading{}.pendingEnd(),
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
