#include "MagicStar/PacketAdapters/P975/P975Actor.h"
#include "MagicStar/PacketAdapters/P975/P975AvailableCommands.h"
#include "MagicStar/PacketAdapters/P975/P975BlockActor.h"
#include "MagicStar/PacketAdapters/P975/P975Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975InventoryTransaction.h"
#include "MagicStar/PacketAdapters/P975/P975BlockProjection.h"
#include "MagicStar/PacketAdapters/P975/P975InitialWorld.h"
#include "MagicStar/PacketAdapters/P975/P975LevelEvent.h"
#include "MagicStar/PacketAdapters/P975/P975PacketRoutes.h"
#include "MagicStar/PacketAdapters/P975/P975PlayerPresentation.h"
#include "MagicStar/PacketAdapters/P975/P975ResourcePacks.h"
#include "MagicStar/PacketAdapters/P975/P975StartGame.h"
#include "MagicStar/ProtocolRegistry.h"
#include "MagicStar/Runtime/IngressConnections.h"
#include "fixtures/ChestMinecartAddActor.h"

#include <stdexcept>

namespace magicstar::tests {
namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string fixture(std::string_view hex) {
    const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    std::string bytes;
    for (std::size_t i = 0; i < hex.size(); i += 2)
        bytes.push_back(static_cast<char>((digit(hex[i]) << 4) | digit(hex[i + 1])));
    return bytes;
}

// The historical 975 offline replay supplied these source and target bodies.
void checkProjection(auto converter, auto converted, std::string const& source, std::string const& target) {
    std::string output = "sentinel";
    require(converter(source, output) == converted && output == target, "975 wire projection differs from fixture");
    for (std::size_t i = 0; i < source.size(); ++i) {
        output = "sentinel";
        require(converter(std::string_view(source).substr(0, i), output) != converted && output == "sentinel",
                "975 projection accepted a truncated body or modified output on failure");
    }
    output = "sentinel";
    require(converter(source + 'x', output) != converted && output == "sentinel", "975 projection accepted trailing bytes");
}

void checkLegacyRosterPlatforms() {
    using namespace packet_adapters;
    using Status = PlayerListConversionStatus;
    const auto add = [](char platform) {
        std::string entry("\x01\x00", 2);
        entry.append(16, '\0');
        entry.append("\x02\x01n\x01x\x01p\x01q", 9);
        entry.push_back(platform);
        entry.append(3, '\0');
        // Empty images, animation and persona lists, flags, trust and profile hash.
        entry.append(40, '\0');
        entry.append(7, '\0');
        return entry;
    };
    const auto remove = std::string("\0\1", 2) + std::string(16, 'r');
    const auto body = '\4' + add(8) + add(8) + remove + add(8);
    const auto expectedBody = '\4' + add(7) + add(8) + remove + add(7);
    std::vector<std::string> expected, actual;
    constexpr auto colour = LegacyPlayerListColour::Present;
    constexpr std::array<std::uint32_t, 2> mapped{0, 3};
    require(ConvertP2225PlayerListToP975(expectedBody, expected) == Status::Converted && expected.size() == 3,
            "mixed legacy roster fixture rejected");
    require(ConvertP2225PlayerListToP975(body, actual, colour, mapped) == Status::Converted && actual == expected,
            "UWP restoration must preserve native Win32, removals and run order");
    const auto reject = [&](std::string_view source, std::span<const std::uint32_t> indices) {
        actual = {"sentinel"};
        require(ConvertP2225PlayerListToP975(source, actual, colour, indices) == Status::Malformed &&
                actual == std::vector<std::string>{"sentinel"}, "invalid roster projection must be atomic");
    };
    reject(expectedBody, mapped);
    reject(body, std::array<std::uint32_t, 1>{2});
    reject(body, std::array<std::uint32_t, 1>{4});
    reject(body, std::array<std::uint32_t, 2>{0, 0});
    reject(body, std::array<std::uint32_t, 2>{3, 0});
    for (std::size_t i = 0; i < body.size(); ++i) reject(std::string_view(body).substr(0, i), mapped);
    reject(body + 'x', mapped);
}

void checkActorProjection() {
    using namespace packet_adapters;
    using Status = P2225ActorDataConversionStatus;
    const auto source = fixtures::kChestMinecartAddActor;
    detail::P2225ActorEnvelope actor;
    require(detail::ReadP2225AddActor(source, actor) == Status::Converted && actor.metadata.size() == 69,
            "native minecart fixture no longer reads as 2225");
    std::string expected(source.substr(0, actor.metadata_offset));
    wire::appendVarUInt32(expected, 67);
    for (const auto& entry : actor.metadata) {
        if (entry.key > 138) continue;
        expected.append(source.substr(entry.begin, entry.selector_offset - entry.begin));
        if (entry.key == 16) {
            const auto block = ProjectP2225BlockNetworkIdToP975(std::bit_cast<std::uint32_t>(entry.integer));
            require(block.has_value(), "native minecart display block lacks a 975 equivalent");
            wire::appendVarUInt32(expected, (*block << 1) ^ (0U - (*block >> 31)));
        } else {
            expected.append(source.substr(entry.value_offset, entry.end - entry.value_offset));
        }
    }
    expected.append(source.substr(actor.metadata_end, actor.passenger_offset - actor.metadata_end));
    checkProjection(ConvertP2225AddActorToP975, Status::Converted, std::string(source), expected);
    require(detail::P975KnownActor("minecraft:zombie") && detail::P975KnownActor("minecraft:xp_orb") &&
            detail::P975KnownActor("minecraft:thrown_trident") && detail::P975KnownActor("minecraft:chest_boat") &&
            !detail::P975KnownActor("minecraft:sulfur_cube") && !detail::P975KnownActor("custom:zombie"),
            "975 actor catalog changed");

    // Keep the two flag words, name and properties while removing new keys,
    // a newer second-word flag and an actor-specific tile in a standalone delta.
    const auto delta = fixture("0105000707025c0707fdffffffffffffffff01100202028c0103030000803f040404017a01020601030000803f09");
    const auto targetDelta = fixture("01030007025c07020404017a01020601030000803f09");
    checkProjection(ConvertP2225ActorDataToP975, Status::Converted, delta, targetDelta);

    P975ItemResolvers items;
    items.target_item = [](std::int16_t item, std::uint32_t) -> std::optional<std::int16_t> {
        return item == 500 ? std::optional<std::int16_t>{5} : std::nullopt;
    };
    auto drop = fixture("f5018201f40103000701f5010024ffff010a00000804006e616d650c006f7061717565e5ae9ee4bd93000000000000000000000000000000000000000000000000000000000000000000040007070204040406e5ae9ee4bd930701012c012603030000a03f01");
    detail::P2225ActorEnvelope itemActor;
    require(detail::ReadP2225AddItemActor(drop, itemActor) == Status::Converted, "2225 dropped item fixture is invalid");
    drop[itemActor.metadata_offset] = 5;
    drop.insert(itemActor.metadata_end, fixture("8c0103030000803f"));
    checkProjection([&](std::string_view body, std::string& output) {
        return ConvertP2225AddItemActorToP975(body, output, items);
    }, Status::Converted, drop,
        fixture("f50182010a03000701f5010024ffff010a00000804006e616d650c006f7061717565e5ae9ee4bd9300000000000000000000000000000000000000000000000000000000000000000004000702040406e5ae9ee4bd9307012c0126030000a03f01"));

    auto player = fixture(
        "0000000000000000000000000000000006706c61796572800100000000000000000000000000000000000000000000000000"
        "000000000000000000000000f40103000701f5010024ffff010a00000804006e616d650c006f7061717565e5ae9ee4bd9300"
        "000000000000000000040007070204040406e5ae9ee4bd930701012c012603030000a03f00009dffffffffffffff00000101"
        "000004000000040000cdcc4c3d0000803fcdcccc3d00000664657669636507000000");
    detail::P2225ActorEnvelope playerActor;
    require(detail::ReadP2225AddPlayer(player, playerActor) == Status::Converted, "2225 add player fixture is invalid");
    player[playerActor.metadata_offset] = 5;
    player.insert(playerActor.metadata_end, fixture("8c0103030000803f"));
    checkProjection([&](std::string_view body, std::string& output) {
        return ConvertP2225AddPlayerToP975(body, output, items);
    }, Status::Converted, player, fixture(
        "0000000000000000000000000000000006706c61796572800100000000000000000000000000000000000000000000000000"
        "0000000000000000000000000a03000701f5010024ffff010a00000804006e616d650c006f7061717565e5ae9ee4bd930000"
        "000000000000000004000702040406e5ae9ee4bd9307012c0126030000a03f00009dffffffffffffff000001010000040000"
        "00040000cdcc4c3d0000803fcdcccc3d000664657669636507000000"));

    const auto attack = fixture("000300800101040a03000701f5010035ffff010a00000804006e616d650c006f7061717565e5ba93e5ad9800010000000f006d696e6563726166743a73746f6e65000000000000803f0000004000004040000000000000000000000000");
    items.native_item = [](std::int16_t item, std::uint32_t) -> std::optional<P975NativeItem> {
        return item == 5 ? std::optional<P975NativeItem>{{500, 0}} : std::nullopt;
    };
    checkProjection([&](std::string_view body, std::string& output) {
        return ConvertP975InventoryTransactionBodyToP2225(body, output, {items, {}});
    }, P975InventoryStatus::Converted, attack,
        fixture("000003008001020400f40103000701f5010035ffff010a00000804006e616d650c006f7061717565e5ba93e5ad9800010000000f006d696e6563726166743a73746f6e65000000000000803f0000004000004040000000000000000000000000"));

    require(ValidateP975NativeGameplayBody(27, fixture("01450600")) &&
            !ValidateP975NativeGameplayBody(27, fixture("0145800400")) &&
            ValidateP975NativeGameplayBody(27, fixture("01020400")) &&
            ValidateP975NativeGameplayBody(27, fixture("01270e00")) &&
            ValidateP975NativeGameplayBody(27, fixture("01400400")), "975 actor event payload policy changed");
    const auto experience = fixture("b610") + std::string(13, '\0');
    checkProjection(ConvertP2225LevelEventToP975, P975LevelEventStatus::Converted, experience, experience);
}

} // namespace

void runP975CodecTests() {
    using namespace packet_adapters;
    checkLegacyRosterPlatforms();
    checkActorProjection();
    require(ProtocolRegistry{}.isEnabled(975) == (backend::kProtocol == 975), "975 escaped the canary gate");
    require(!OwnsLatestIngress(975, LatestLoginState::None) && OwnsLatestIngress(975, LatestLoginState::Forwarded),
            "975 ingress ownership must follow admission");
    for (std::uint32_t id = 353; id <= 360; ++id) {
        require(OmitP975ServerPacket(id) && ClassifyP975ClientPacket(id) == P975ClientRoute::Discard,
                "2225-only packet reached the 975 route");
    }
    require(ClassifyP975ClientPacket(8) == P975ClientRoute::Bootstrap &&
            ClassifyP975ClientPacket(27) == P975ClientRoute::World &&
            ClassifyP975ClientPacket(147) == P975ClientRoute::World &&
            ClassifyP975ClientPacket(307) == P975ClientRoute::World &&
            ClassifyP975ClientPacket(322) == P975ClientRoute::Discard && OmitP975ServerPacket(320),
            "975 packet phase or omission policy changed");
    const auto preserved = [](std::uint32_t id, std::string const& body) {
        checkProjection([=](std::string_view source, std::string& output) {
            return ConvertP2225GameplayToP975(id, source, output);
        }, P975GameplayStatus::Converted, body, body);
    };
    preserved(96, fixture("62"));
    for (const auto effect : {"3c", "40", "4a"}) preserved(28, fixture(std::string("0101") + effect + "0201020100"));
    require(!ValidateP975NativeGameplayBody(28, fixture("01014c0201020100")),
            "the 2225-only freezing effect has no matching 975 effect");
    preserved(36, fixture("2a1c040106021e0a02"));
    require(!ValidateP975NativeGameplayBody(36, fixture("2a00040106021e0a02")),
            "the server notification is restricted to dimension acknowledgements");
    require(!ValidateP975NativeGameplayBody(96, fixture("b402")), "975 accepted the 2225-only Cushion type");
    preserved(114, fixture("016501017601"));
    preserved(161, fixture("01") + std::string(32, '\0') + fixture("010000803f018001"));
    preserved(189, fixture("0466616c6c01046c6f7374"));
    preserved(303, fixture("2180012e01"));
    preserved(307, fixture("0204010406"));
    preserved(344, fixture("000181010e01"));
    preserved(344, fixture("01018101036461790e010102046461776e020102000000"));
    preserved(344, fixture("0281010102046461776e0200"));
    preserved(344, fixture("0381010102"));
    require(!ValidateP975NativeGameplayBody(344, fixture("0400")), "975 accepted an unknown clock operation");

    // Source/target replay from the pinned Go codecs. Retain the supported
    // overload, drop the POI-only command, and keep the enum indices stable.
    const auto commands = fixture(
        "01036f6e6502056669727374067365636f6e640001016501000000000105636861696e010001020872657461696e65640464657363"
        "00000561646d696e00000000010000000002000307636f6d6d616e6459001000000005666978656400003000000004736f667400"
        "0010040000000103706f695700100000000772656d6f76656400000003616e79ffffffff0001000103706f6958001000000001016401017600");
    checkProjection(ConvertP2225AvailableCommandsToP975, P975AvailableCommandsConversionStatus::Converted,
        commands, fixture(
        "01036f6e6502056669727374067365636f6e640001016501000000000105636861696e010001010872657461696e65640464657363"
        "00000561646d696e00000000010000000001000307636f6d6d616e6457001000000005666978656400003000000004736f667400001004000001016401017600"));

    checkProjection(ConvertP2225DimensionDataToP975, DimensionData975Status::Converted,
                    fixture("0106637573746f6d7f800602d00f00000000000000000000000000000000000000"),
                    fixture("0106637573746f6d80057f02d00f"));
    checkProjection(ConvertP2225ResourcePacksInfoToP975, ResourcePackConversionStatus::Converted,
                    std::string(22, '\0'), std::string(23, '\0'));
    const auto start = fixture(
        "5e30000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
        "000000000000000000000000000000000307696e74656765720002ffffffff07626f6f6c65616e00010105666c6f61740003"
        "0000003f00000000000000030000000000000000000000000000012a0000000000000000000000000000000000066f726163"
        "6c650000000000000000000000000000000007312e32362e34300a000040e201000000000000000000000000000000000000"
        "0000000101000006736572766572087363656e6172696f05776f726c64056f776e6572");
    const auto targetStart = fixture(
        "5e30000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
        "0000000000000000000000000000000307696e74656765720002ffffffff0f07626f6f6c65616e00010105666c6f61740003"
        "0000003f00000000000000060000000000000000000000000000012a000000000000000000000000000000066f7261636c65"
        "0000000000000000000000000000000007312e32362e34300a0000b168de3a00000000000000000000000000000000000000"
        "000001000006736572766572087363656e6172696f05776f726c64056f776e6572");
    checkProjection([](std::string_view body, std::string& output) {
        P975StartGameSourceMetadata metadata;
        return ConvertP2225StartGameToP975Vanilla(body, output, metadata, {987654321, false});
    }, StartGameConversionStatus::Converted, start, targetStart);
    const auto sleep = fixture("92990103146f766572776f726c64506c61796572436f756e74040313736c656570696e67506c61796572436f756e7402030b61626c65546f536c6565700200");
    checkProjection(ConvertP2225LevelEventGenericToP975, P975LevelEventStatus::Converted, sleep, sleep);
    const auto extraTag = fixture("01066e657754616701");
    auto extendedSleep = sleep;
    extendedSleep.insert(extendedSleep.size() - 1, extraTag);
    checkProjection(ConvertP2225LevelEventGenericToP975, P975LevelEventStatus::Converted, extendedSleep, sleep);
    auto explosion = fixture("d41f050672616469757300008040030473697a65020505706f733078000080400505706f733079000080420505706f73307a0000c0c005076f726967696e580000404005076f726967696e590000824205076f726967696e5a0000e0c000");
    checkProjection(ConvertP2225LevelEventGenericToP975, P975LevelEventStatus::Converted, explosion, explosion);
    auto extendedExplosion = explosion;
    extendedExplosion.insert(extendedExplosion.size() - 1, extraTag);
    checkProjection(ConvertP2225LevelEventGenericToP975, P975LevelEventStatus::Converted, extendedExplosion, explosion);
    explosion.replace(explosion.find("radius") + 6, 4, fixture("0000c07f"));
    std::string output = "sentinel";
    require(ConvertP2225LevelEventGenericToP975(explosion, output) != P975LevelEventStatus::Converted && output == "sentinel",
            "975 explosion accepted a nonfinite radius");

    const auto sign = fixture("2180012e0a00010749735761786564000a0946726f6e74546578740804546578740c68656c6c6f0ae4b896e7958c0809546578744f776e657206617574686f72010e49676e6f72654c69676874696e6701011150657273697374466f726d617474696e6701030d5369676e54657874436f6c6f72ff83f80f000a084261636b54657874010f48696465476c6f774f75746c696e6500080454657874046261636b0008026964045369676e03017821030179800103017a2e00");
    checkProjection(ConvertP975BlockActorDataToP2225, P975BlockActorStatus::kConverted, sign, sign);
    checkProjection(ConvertP2225BlockActorDataToP975, P975BlockActorStatus::kConverted, sign, sign);
    auto extendedSign = sign;
    extendedSign.insert(extendedSign.find("BackText") - 2 - 1, extraTag);
    extendedSign.insert(extendedSign.size() - 1, extraTag);
    checkProjection(ConvertP2225BlockActorDataToP975, P975BlockActorStatus::kConverted, extendedSign, sign);
    require(ConvertP975BlockActorDataToP2225(extendedSign, output) == P975BlockActorStatus::kUnsupported &&
            output == "sentinel", "975 accepted unverified fields in a client sign edit");
    auto displaced = sign;
    displaced[0] = '\0';
    require(ConvertP975BlockActorDataToP2225(displaced, output) == P975BlockActorStatus::kMalformed && output == "sentinel",
            "975 sign accepted inconsistent coordinates");
    const auto chest = fixture("0201040a0008026964054368657374030178020301790103017a040107706169727861630100");
    checkProjection(ConvertP2225BlockActorDataToP975, P975BlockActorStatus::kConverted, chest, chest);
    require(ConvertP975BlockActorDataToP2225(chest, output) == P975BlockActorStatus::kUnsupported && output == "sentinel",
            "a server chest update must not open the client block entity edit route");

    const auto skin = fixture(
        "04030201efbeadde0c0b0a090807060504736b696e09646973636172646564027b7d010000000100000004010203040100000001000000010000000405060708"
        "010000000000204000000000000000000000000000027b7d03312e3009616e696d6174696f6e04636170650466756c6c0477696465072331313232333301000000"
        "0570696563650c706572736f6e615f657965732430303131323233332d343435352d363637372d383839392d616162626363646465656666010770726f64756374"
        "010000000c706572736f6e615f65796573040000000923313132323333343409236666613132373232092330306161626263630223300101000101036e6577036f6c6401");
    const auto nativeSkin = fixture(
        "04030201efbeadde0c0b0a090807060504736b696e027b7d010000000100000004010203040101000000010000000405060708010000204000000000000000000000"
        "027b7d03312e3009616e696d6174696f6e04636170650466756c6c01332211ff010570696563650d0000007766554433221100ffeeddccbbaa9988010770726f64756374"
        "010465796573443322112227a1ffccbbaa00000000000101000101047472756500036e6577036f6c64");
    checkProjection(ConvertP975PlayerSkinToP2225, P975PresentationStatus::kConverted, skin, nativeSkin);

    std::size_t missing = 0;
    for (const auto& row : detail::kP975BlockProjectionRows) {
        require(MatchesP975BlockProjectionSource(row.source, row.sourceHash) &&
                !MatchesP975BlockProjectionSource(row.source, row.sourceHash ^ 1), "975 source palette hash mismatch");
        if (!ProjectP2225BlockNetworkIdToP975(row.source)) ++missing;
        require(ProjectP2225TerrainBlockToP975(row.source).has_value(), "975 terrain lacks a display projection");
    }
    require(detail::kP975BlockProjectionRows.size() == 23960 && missing == 2090, "975 palette coverage changed");
}

} // namespace magicstar::tests
