#include "fixtures/ChestMinecartAddActor.h"
#include "fixtures/GrindstoneRequest.h"
#include "MagicStar/PacketAdapters/P2168/P2168Actor.h"
#include "MagicStar/PacketAdapters/P2168/P2168Ingress.h"
#include "MagicStar/PacketAdapters/P2168/P2168InventoryEgress.h"
#include "MagicStar/PacketAdapters/P2168/P2168ItemRegistry.h"
#include "MagicStar/PacketAdapters/P2193/P2193Ingress.h"
#include "MagicStar/PacketAdapters/P2193/P2193SharedPlay.h"
#include "MagicStar/PacketAdapters/P2193/P2193WorldContent.h"
#include "MagicStar/PacketAdapters/P2193/P2193WorldEgress.h"
#include "MagicStar/PacketAdapters/P2225/P2225AddActor.h"
#include "MagicStar/PacketAdapters/P2168/P2168Map.h"
#include "MagicStar/PacketAdapters/P2225/P2225LegacyLevelEvent.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace magicstar::tests {
namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkLegacyOptionalPackets() {
    using namespace packet_adapters;
    using Commit = P2168IngressCommit;
    using Gate = P2193IngressGate;
    constexpr P2168IngressPlayerView player{12, {}, std::string_view{"verified-player"}};
    const auto prepare = [](std::uint32_t id, std::string_view body, const P2168IngressPlayerView& sender) {
        return PrepareP2168IngressPayload(body, id, 0, sender, {}).commit;
    };
    const std::pair<std::uint32_t, std::string_view> accepted[] = {
        {27, {"\x0c\x01\0\0", 4}},
        {177, {"\x04test\x03" "a\0b", 9}},
        {190, {"\x01\x04test\x03" "a\0b", 10}},
        {194, {"\x04\x02\x03\x01\x01\0\x02\x02\x04test", 13}},
    };
    for (const auto& [id, body] : accepted) {
        require(ValidateLegacyOptionalRequest(id, body, 12) && prepare(id, body, player) == Commit::SpawnedPlayer,
                "common body can only proceed through the spawned-player commit");
        require(ClassifyP2193IngressRequest(id).gate == Gate::SpawnedPolicy &&
                    ClassifyP2193IngressRequest(id | 0x400U).gate == Gate::Discard &&
                    prepare(id | 0x1000U, body, player) == Commit::Discard &&
                    prepare(id, body, {12, {}, {}}) == Commit::Discard,
                "optional requests must not borrow a primary or authenticated identity");
        for (std::size_t length = 0; length < body.size(); ++length)
            require(!ValidateLegacyOptionalRequest(id, body.substr(0, length), 12), "truncated request");
        require(!ValidateLegacyOptionalRequest(id, std::string(body) + '\0', 12), "trailing request bytes");
    }
    require(!ValidateLegacyOptionalRequest(27, accepted[0].second, 13) &&
                !ValidateLegacyOptionalRequest(27, {"\x0c\x02\0\0", 4}, 12) &&
                !ValidateLegacyOptionalRequest(27, {"\x0c\x01\x02\0", 4}, 12), "actor claims stay scoped");
    require(!ValidateLegacyOptionalRequest(177, {"\x81\x00x\0", 4}, 12) &&
                !ValidateLegacyEditorNetwork({"\x02\x01x\0", 4}) &&
                ValidateP2193SharedPlayNotification(190, accepted[2].second), "editor and script framing");
    auto malformedGameTest = std::string(accepted[3].second);
    malformedGameTest[2] = '\x04';
    require(!ValidateLegacyOptionalRequest(194, malformedGameTest, 12), "invalid native rotation");
    for (std::uint32_t id = 353; id <= 360; ++id) {
        const bool newRequest = id % 2 == 0 || id == 357;
        require(IsLegacySourceOnlyNotification(id) == (id % 2 == 1) &&
                    IsLegacySourceOnlyRequest(id) == newRequest &&
                    (ClassifyP2193IngressRequest(id).gate == Gate::Discard) == newRequest &&
                    (prepare(id, {}, player) == Commit::Discard) == newRequest,
                "source-only requests and notifications have directional policies");
    }
}

void checkLegacyMinecartProjection() {
    using namespace packet_adapters;
    using Status = P2225ActorDataConversionStatus;
    using Disposition = P2193WorldSendDisposition;
    constexpr auto source = fixtures::kChestMinecartAddActor;
    detail::P2225ActorEnvelope view;
    require(detail::ReadP2225AddActor(source, view) == Status::Converted &&
                view.actor_type == "minecraft:chest_minecart" && !view.passenger_present && source.back() == '\0',
            "native capture contains a complete chest minecart with an empty passenger optional");

    std::string p2168;
    const auto p2193 = PrepareP2193WorldPayload(DescribeP2193WorldPacket(13), std::string(source), {});
    require(ConvertP2225AddActorToP2168(source, p2168) == Status::Converted &&
                p2193.disposition == Disposition::Forward && p2193.bytes == p2168 &&
                p2193.bytes.size() == 433 && p2193.bytes == source.substr(0, 433),
            "2193 must project the captured AddActor and strip only the empty passenger optional");

    detail::StartGameCursor prefix(source);
    (void)prefix.signed64();
    const auto runtimeOffset = prefix.offset();
    const auto runtime = prefix.var64();
    std::string actorData(source.substr(runtimeOffset, prefix.offset() - runtimeOffset));
    actorData.append(source.substr(view.metadata_offset, view.metadata_end - view.metadata_offset));
    actorData.append(3, '\0'); // No actor properties and a zero tick.
    const auto dataRoute = DescribeP2193WorldPacket(39);
    const P2225MinecartDisplayActor chest{runtime, view.actor_type};
    const P2225MinecartDisplayActor wrongRuntime{runtime + 1, view.actor_type};
    const P2225MinecartDisplayActor wrongType{runtime, "minecraft:horse"};
    const auto update = PrepareP2193WorldPayload(dataRoute, actorData, {.minecart = &chest});
    std::string output = "unchanged";
    require(update.disposition == Disposition::Forward && update.bytes == actorData &&
                ConvertP2225ActorDataToP2193(actorData, output, &wrongRuntime) == Status::Unsupported &&
                ConvertP2225ActorDataToP2193(actorData, output, &wrongType) == Status::Unsupported &&
                ConvertP2225ActorDataToP2168(actorData, output, &wrongRuntime) == Status::Unsupported &&
                ConvertP2225ActorDataToP2168(actorData, output, &wrongType) == Status::Unsupported &&
                output == "unchanged",
            "a supplied display binding must still match the published runtime and actor type");
    require(ConvertP2225ActorDataToP2193(actorData, output) == Status::Converted && output != actorData &&
                ConvertP2225ActorDataToP2168(actorData, p2168) == Status::Converted && p2168 == output,
            "both projections preserve an unbound metadata update without the ambiguous display tile");

    const auto typeLengthOffset = prefix.offset();
    (void)prefix.var32();
    const auto withType = [&](std::string_view body, std::string_view type) {
        std::string actor(body.substr(0, typeLengthOffset));
        wire::appendVarUInt32(actor, static_cast<std::uint32_t>(type.size()));
        actor.append(type);
        actor.append(body.substr(prefix.offset() + view.actor_type.size()));
        return actor;
    };
    // These four AddActor cases replace only the type in the captured chest body.
    for (std::string_view type : {"minecraft:minecart", "minecraft:hopper_minecart",
                                 "minecraft:tnt_minecart", "minecraft:command_block_minecart"}) {
        const auto synthetic = withType(source, type);
        const auto expected = std::string_view(synthetic).substr(0, synthetic.size() - 1);
        const auto spawn = PrepareP2193WorldPayload(DescribeP2193WorldPacket(13), synthetic, {});
        const P2225MinecartDisplayActor identity{runtime, type};
        const auto projectedUpdate = PrepareP2193WorldPayload(dataRoute, actorData, {.minecart = &identity});
        require(ConvertP2225AddActorToP2168(synthetic, p2168) == Status::Converted && p2168 == expected &&
                    spawn.disposition == Disposition::Forward && spawn.bytes == expected &&
                    ConvertP2225ActorDataToP2168(actorData, p2168, &identity) == Status::Converted &&
                    p2168 == actorData && projectedUpdate.disposition == Disposition::Forward &&
                    projectedUpdate.bytes == actorData,
                "both protocols preserve the synthetic minecart's type and runtime and accept its display update");
    }
    const auto otherActor = withType(source, "minecraft:horse");
    const auto unknownActor = withType(source, "example:hopper_minecart");
    const auto display = std::ranges::find_if(view.metadata, [](const auto& entry) {
        return entry.key == 16 && entry.type == 2 && entry.integer != 0;
    });
    require(display != view.metadata.end() && !ProjectP2225BlockNetworkIdToP2193(0xffffffffU) &&
                !ProjectP2225BlockNetworkIdToP2168(0xffffffffU),
            "the fixture contains a display value and the replacement block is outside the strict table");
    auto unmapped = std::string(source);
    unmapped.replace(display->value_offset, display->end - display->value_offset, 1, '\x01');
    output = "unchanged";
    require(
                ConvertP2225AddActorToP2193(unknownActor, output) == Status::Unsupported &&
                PrepareP2193WorldPayload(DescribeP2193WorldPacket(13), unknownActor, {}).disposition ==
                    Disposition::Skip &&
                ConvertP2225AddActorToP2193(source.substr(0, 433), output) == Status::Malformed &&
                ConvertP2225AddActorToP2168(unknownActor, output) == Status::Unsupported &&
                output == "unchanged",
            "unknown actor types and incomplete bodies stay closed");
    for (const auto& actor : {otherActor, unmapped}) {
        require(ConvertP2225AddActorToP2193(actor, output) == Status::Converted &&
                    ConvertP2225AddActorToP2168(actor, p2168) == Status::Converted && p2168 == output &&
                    output.size() < actor.size() - 1 &&
                    convertP2225AddActorToP1001(actor, output) == Status::Converted && output.size() < p2168.size(),
                "an ambiguous or unmapped display field cannot hide an otherwise supported actor");
    }

    using namespace std::string_view_literals;
    constexpr auto metadata = "\1\3\4\4\4\1x\x90\1\0\0\1\27\2\2\1\0\0\0"sv;
    require(convertP2225ActorDataToP1001(metadata, output) == Status::Converted &&
                output == "\1\1\4\4\1x\0\0\0"sv &&
                ConvertP2225ActorDataToP2168(metadata, output) == Status::Converted &&
                output == "\1\1\4\4\4\1x\0\0\0"sv &&
                ConvertP2225ActorDataToP2193(metadata, output) == Status::Converted &&
                output == "\1\1\4\4\4\1x\0\0\0"sv,
            "unknown keys and unmapped visual states are removed while preserving target metadata selectors");

    auto zeroBlock = std::string(source);
    zeroBlock.replace(display->value_offset, display->end - display->value_offset, 1, '\0');
    const auto zeroHorse = withType(zeroBlock, "minecraft:horse");
    const auto zeroExpected = std::string_view(zeroHorse).substr(0, zeroHorse.size() - 1);
    require(ConvertP2225AddActorToP2168(zeroHorse, p2168) == Status::Converted && p2168 == zeroExpected &&
                ConvertP2225AddActorToP2193(zeroHorse, output) == Status::Converted && output == zeroExpected,
            "zero display metadata remains valid and byte-preserving for other actor types");
}

std::optional<std::string> equipmentFixtureDigest(std::string_view nbt) {
    using namespace packet_adapters;
    const auto& facts = detail::kP2168ItemRegistryFacts;
    if (nbt == std::string_view{"\x0a\0\0", 3}) return std::string(facts.front().nbt_sha256);
    std::size_t offset = 1;
    const auto nameSize = wire::readVarUInt<std::uint32_t>(nbt, offset);
    if (!nameSize || *nameSize > nbt.size() - offset) return {};
    const auto paddedName = nbt.substr(offset, *nameSize);
    const auto name = paddedName.substr(0, paddedName.find(' '));
    const auto found = std::lower_bound(facts.begin(), facts.end(), name,
        [](const auto& fact, std::string_view identifier) { return fact.name < identifier; });
    if (found == facts.end() || found->name != name) return {};
    return std::string(found->nbt_sha256);
}

packet_adapters::P2168PreparedItemRegistry makeP2168EquipmentRegistry() {
    using namespace packet_adapters;
    const auto& facts = detail::kP2168ItemRegistryFacts;
    std::string source;
    wire::appendVarUInt32(source, static_cast<std::uint32_t>(facts.size()));
    for (const auto& fact : facts) {
        wire::appendVarUInt32(source, static_cast<std::uint32_t>(fact.name.size()));
        source.append(fact.name);
        const auto id = static_cast<std::uint16_t>(fact.source_id);
        source.push_back(static_cast<char>(id & 0xffU));
        source.push_back(static_cast<char>(id >> 8));
        source.push_back(static_cast<char>(fact.component_based));
        const auto version = static_cast<std::uint32_t>(fact.version);
        wire::appendVarUInt32(source, (version << 1) ^ (0U - (version >> 31)));
        source.push_back('\x0a');
        // The test digest identifies the fact in a synthetic compound's root name.
        const auto nameSize = static_cast<std::uint32_t>(fact.nbt_size - (fact.nbt_size <= 130 ? 3 : 4));
        wire::appendVarUInt32(source, nameSize);
        if (nameSize != 0) {
            require(nameSize >= fact.name.size(), "registry fixture name must fit the NBT size");
            source.append(fact.name);
            source.append(nameSize - fact.name.size(), ' ');
        }
        source.push_back('\0');
    }
    P2168PreparedItemRegistry registry;
    require(PrepareP2168ItemRegistry(source, equipmentFixtureDigest, registry) ==
                P2168ItemRegistryStatus::Converted && registry.binding,
            "prepare a real 2168 item binding with a deterministic registry fixture");
    return registry;
}

void checkP2168InventoryEgress(const packet_adapters::P2168ItemBinding& binding) {
    using namespace packet_adapters;
    using Status = P2168InventoryStatus;
    const std::string emptyInventory(12, '\0');
    const std::string transaction(4, '\0');
    const std::string_view targetTransaction("\0\0\x01\0\x01\0", 6);
    std::string body;
    require(ConvertP2168BootstrapInventory(30, transaction, body) == Status::Converted &&
                body == targetTransaction &&
                ConvertP2168BoundInventory(30, transaction, body, binding) == Status::Converted &&
                body == targetTransaction,
            "bound and early transactions should project the same empty transaction");
    require(ConvertP2168BootstrapInventory(50, emptyInventory, body) == Status::Converted &&
                body == emptyInventory &&
                ConvertP2168BoundInventory(50, emptyInventory, body, binding) == Status::Converted &&
                body == emptyInventory,
            "bound and early slots should preserve the empty item sentinel");
    require(ConvertP2168BootstrapInventory(49, emptyInventory, body) == Status::Unsupported &&
                ConvertP2168BootstrapInventory(50, {}, body) == Status::Malformed &&
                body == emptyInventory,
            "the queue needs to distinguish deferrable content from a malformed slot");
    require(ConvertP2168BoundInventory(49, emptyInventory, body, binding) == Status::Converted &&
                body == emptyInventory,
            "inventory content requires a binding before projection");

    // The server's error for request -7 and success for -8 carry no item changes.
    constexpr std::string_view decisions("\2\1\15\0\0\17\1\0", 8);
    constexpr std::string_view expected("\2\1\15\1\0\0\17\1\1\0", 10);
    require(P2225ItemStackResponseToP2168(decisions, body) == Status::Converted && body == expected,
            "preserve the stack status and request ID when adding 2168 optional markers");
    require(P2225ItemStackResponseToP2168(decisions.substr(0, 7), body) == Status::Malformed &&
                P2225ItemStackResponseToP2168(std::string_view("\1\104\15\0", 4), body) == Status::Unsupported &&
                body == expected,
            "invalid stack decisions must leave the output unchanged");

    const auto emptyContent = std::string("\7\1", 2) + std::string(18, '\0');
    const auto clearedSlot = std::string("\7\4", 2) + std::string(10, '\0');
    require(ConvertP2168BoundInventory(49, emptyContent, body, binding) == Status::Converted && body == emptyContent &&
                ConvertP2168BoundInventory(50, clearedSlot, body, binding) == Status::Converted && body == clearedSlot,
            "keep the server inventory window and slot on subsequent item updates");
}

void checkP2168IngressPreparation(const packet_adapters::P2168ItemBinding& binding) {
    using namespace packet_adapters;
    using Commit = P2168IngressCommit;
    const P2168IngressPlayerView player{12, 34, std::string_view{"verified-player"}};
    const auto prepare = [](std::uint32_t header, std::string_view body,
                            const P2168IngressPlayerView& sender,
                            const P2168TransactionResolvers& resolvers = {},
                            InventoryRequestObservation* observation = nullptr) {
        std::string frame;
        wire::appendVarUInt32(frame, header);
        const auto headerSize = frame.size();
        frame.append(body);
        return PrepareP2168IngressPayload(frame, header, headerSize, sender, resolvers, observation);
    };
    const auto handshake = prepare(4, {}, {});
    require(handshake.commit == Commit::CurrentBinding && !handshake.replacement,
            "the handshake uses the current binding gate and preserves the original frame");
    require(prepare(4, "trailing", {}).commit == Commit::Unaccepted,
            "a malformed handshake must use the failure policy");
    const auto cache = prepare(129, std::string_view("\x01", 1), {});
    require(cache.commit == Commit::CurrentBinding &&
                cache.replacement == std::string("\x81\x01\0", 3),
            "cache negotiation rewrites only the body after the canonical header");
    const auto disabledCache = prepare(129, std::string_view("\0", 1), {});
    require(disabledCache.commit == Commit::CurrentBinding &&
                disabledCache.replacement == cache.replacement &&
                prepare(129, std::string_view("\x02", 1), {}).commit == Commit::Unaccepted,
            "cache negotiation accepts both bool values and requires a complete bool");
    require(prepare(129 | 0x400U, std::string_view("\1", 1), {}).commit == Commit::Discard &&
                prepare(129 | 0x1000U, std::string_view("\1", 1), {}).commit == Commit::Discard &&
                prepare(135, {}, {}).commit == Commit::Discard &&
                prepare(135 | 0x400U, "stale blob list", {}).commit == Commit::Discard,
            "only a primary cache status can affect the uncached route");
    const auto subchunk = std::string("\0\1\xff\1\0", 5) + std::string(12, '\0');
    const auto preparedSubchunk = prepare(175, subchunk, {});
    require(preparedSubchunk.commit == Commit::CurrentBinding && !preparedSubchunk.replacement &&
                prepare(175 | 0x400U, subchunk, {}).commit == Commit::Discard &&
                prepare(175 | 0x1000U, subchunk, {}).commit == Commit::Discard &&
                prepare(175, std::string_view(subchunk).substr(0, subchunk.size() - 1), {}).commit ==
                    Commit::Unaccepted,
            "validated primary subchunk requests keep their frame and secondary requests are discarded");
    const auto request = prepare(60, std::string_view("\x03", 1), player);
    require(request.commit == Commit::CurrentPlayer && !request.replacement,
            "difficulty requires a current player with the original body");
    require(prepare(60 | 0x400U, std::string_view("\x03", 1), player).commit == Commit::Unaccepted &&
                prepare(60, std::string_view("\x03", 1), {}).commit == Commit::Unaccepted,
            "the player route requires primary and published runtime identity");

    const P2168IngressPlayerView announced{12, {}, {}};
    auto respawn = std::string(12, '\0') + std::string("\x02\x0c", 2);
    const auto initialized = std::string_view("\x0c", 1);
    const auto respawnAck = prepare(45, respawn, announced);
    const auto initializedAck = prepare(113, initialized, announced);
    require(respawnAck.commit == Commit::AnnouncedPlayer && !respawnAck.replacement &&
                initializedAck.commit == Commit::AnnouncedPlayer && !initializedAck.replacement,
            "world acknowledgements use the announced player and keep the native frame");
    for (auto state : {'\0', '\x01', '\x03'}) {
        respawn[12] = state;
        require(prepare(45, respawn, announced).commit == Commit::Discard,
                "only client-ready Respawn can enter the native route");
    }
    respawn[12] = '\x02';
    require(prepare(45 | 0x400U, respawn, announced).commit == Commit::Discard &&
                prepare(45 | 0x1000U, respawn, announced).commit == Commit::Discard &&
                prepare(45, respawn, {}).commit == Commit::Discard &&
                prepare(45, respawn, {13, {}, {}}).commit == Commit::Discard &&
                prepare(113 | 0x400U, initialized, announced).commit == Commit::Discard &&
                prepare(113, initialized, {13, {}, {}}).commit == Commit::Discard &&
                prepare(113, std::string_view("\0", 1), {0, {}, {}}).commit == Commit::Discard &&
                prepare(113, std::string_view("\x0c\0", 2), announced).commit == Commit::Discard,
            "world acknowledgements require a complete primary frame naming the nonzero announced player");

    const auto animation = std::string("\x01\x0c\0\0\0\0\0", 7);
    const auto swing = prepare(44, animation, player);
    require(swing.commit == Commit::SpawnedPlayer && swing.replacement == ',' + animation + '\0',
            "owned animation retains the native main-hand conversion and requires spawn at commit");
    require(prepare(44, animation, announced).commit == Commit::Discard &&
                prepare(44, animation, {13, {}, player.boundUuid}).commit == Commit::Discard &&
                prepare(44 | 0x1000U, animation, player).commit == Commit::Discard &&
                prepare(44, std::string_view(animation).substr(0, 6), player).commit == Commit::Discard,
            "a nonprimary, unbound, wrong-player or truncated animation is consumed");
    const auto block = std::string(3, '\0') + std::string("\x0a\0\x03\0\x02\0", 6);
    require(prepare(56, block, player).commit == Commit::BoundPlayer &&
                prepare(56, block, P2168IngressPlayerView{12, 34, {}}).commit == Commit::Unaccepted,
            "block actor data requires a bound player and the live identity check");
    const P2168TransactionResolvers equipmentResolvers{{&binding}, {}};
    constexpr std::uint64_t equipmentRuntime = 0x10000000cULL;
    const P2168IngressPlayerView equipmentPlayer{equipmentRuntime, {}, player.boundUuid};
    const auto equipmentTail = std::string(8, '\0') + std::string("\x03\x04\0", 3);
    const auto equipmentBody = std::string("\x8c\x80\x80\x80\x10") + equipmentTail;
    const auto equipment = prepare(31, equipmentBody, equipmentPlayer, equipmentResolvers);
    require(equipment.commit == Commit::BoundPlayerAndItemBinding &&
                equipment.replacement == '\x1f' + equipmentBody,
            "equipment from the bound actor uses both live-session checks and returns a replacement");
    require(prepare(31, equipmentBody, player, equipmentResolvers).commit == Commit::Unaccepted,
            "equipment from a different actor must not enter the converter");
    require(prepare(31, equipmentBody, {{}, {}, player.boundUuid}, equipmentResolvers).commit ==
                Commit::Discard &&
                prepare(31, '\0' + equipmentTail, {0, {}, player.boundUuid}, equipmentResolvers).commit ==
                    Commit::Discard,
            "equipment requires a present, nonzero published runtime");
    require(prepare(31, equipmentBody, {equipmentRuntime, {}, {}}, equipmentResolvers).commit ==
                Commit::Discard &&
                prepare(31, equipmentBody, {equipmentRuntime, {}, std::string_view{}},
                        equipmentResolvers).commit == Commit::Discard,
            "equipment requires a bound UUID");
    require(prepare(31 | 0x400U, equipmentBody, equipmentPlayer, equipmentResolvers).commit ==
                Commit::Discard &&
                prepare(31 | 0x1000U, equipmentBody, equipmentPlayer, equipmentResolvers).commit ==
                    Commit::Discard,
            "equipment requires the primary sender and recipient");
    require(prepare(31, equipmentBody, equipmentPlayer).commit == Commit::Discard,
            "equipment requires the published item binding, even for an empty item");
    const auto overlongRuntime = std::string("\x8c\x80\x80\x80\x90\0", 6);
    require(prepare(31, overlongRuntime + equipmentTail, equipmentPlayer, equipmentResolvers).commit ==
                Commit::Unaccepted &&
                prepare(31, "\x8c", equipmentPlayer, equipmentResolvers).commit == Commit::Unaccepted,
            "equipment requires a complete canonical runtime identity");

    const auto singleRequest = std::string("\x21\0\0\0\0\0\0", 7);
    const auto stackRequests = '\x01' + singleRequest;
    const auto transaction = std::string_view("\0\0\x01\0\x01\0", 6);
    const auto checkInventory = [&](std::uint32_t id, std::string_view body) {
        const auto result = prepare(id, body, player, equipmentResolvers);
        require(result.commit == Commit::BoundPlayerAndItemBinding && result.replacement,
                "parsed inventory operations require an authenticated player and published table");
        require(prepare(id, body, {}, equipmentResolvers).commit == Commit::Discard &&
                    prepare(id | 0x400U, body, player, equipmentResolvers).commit == Commit::Discard,
                "an unbound or non-primary inventory request must be discarded");
    };
    checkInventory(30, transaction);
    checkInventory(147, stackRequests);

    auto grindstoneResolvers = equipmentResolvers;
    grindstoneResolvers.item.named =
        [](std::string_view name, std::uint32_t metadata) -> std::optional<ItemIdentity> {
            if (name != "minecraft:iron_pickaxe" || metadata != 0) return std::nullopt;
            return ItemIdentity{std::string(name), 0};
        };
    InventoryRequestObservation grindstoneObservation;
    const auto grindstone = prepare(
        147, fixtures::kP2168GrindstoneRequestSource, player, grindstoneResolvers, &grindstoneObservation);
    std::string expectedGrindstone("\x93\x01", 2);
    expectedGrindstone.append(fixtures::kP2168GrindstoneRequestNative);
    require(grindstone.commit == Commit::BoundPlayerAndItemBinding &&
                grindstone.replacement == expectedGrindstone &&
                grindstoneObservation.total == 1 && grindstoneObservation.captured().size() == 1 &&
                grindstoneObservation.captured().front() == -7,
            "the captured 2168 grindstone request reaches BDS byte-exactly with request ID -7");

    const std::string prefix(8 * 4, '\0');
    const std::string motion(3 + 2 * 4 + 1 + 3 * 4, '\0');
    const std::string suffix(7 * 4, '\0');
    const auto plainMovement = prefix + '\0' + motion + std::string(5, '\0') + suffix;
    InventoryRequestObservation movementObservation;
    const auto movement = prepare(144, plainMovement, {}, equipmentResolvers, &movementObservation);
    require(movement.commit == Commit::CurrentBinding && movement.replacement &&
                movementObservation.captured().empty(),
            "plain movement retains the existing route and conversion");
    const auto nestedRequest = prefix + '\0' + motion + std::string("\0\x01\x01", 3) +
        singleRequest + std::string(3, '\0') + suffix;
    checkInventory(144, nestedRequest);
    for (const auto& [id, body] : {std::pair{144U, nestedRequest}, std::pair{147U, stackRequests}}) {
        InventoryRequestObservation observation;
        const auto prepared = prepare(id, body, player, equipmentResolvers, &observation);
        require(prepared.commit == Commit::BoundPlayerAndItemBinding &&
                    prepared.replacement == prepare(id, body, player, equipmentResolvers).replacement &&
                    observation.total == 1 && observation.captured().front() == -17,
                "observe the signed stack request id through either 2168 ingress lane");
    }
    for (const auto flag : {'\x44', '\x48'}) {
        const auto itemFlag = prefix + '\x01' + '\x01' + flag + motion + std::string(5, '\0') + suffix;
        checkInventory(144, itemFlag);
    }

    const auto disconnect = prepare(5, std::string_view("\0\x01", 2), {});
    require(disconnect.commit == Commit::ConnectionService && !disconnect.replacement &&
                prepare(5, {}, {}).commit == Commit::Discard,
            "well-formed terminal control uses the connection gate and invalid control is discarded");
    for (auto id : {27U, 30U, 94U, 147U, 156U, 305U}) {
        require(prepare(id, {}, {}).commit == Commit::Discard, "explicit no-data route");
    }
    for (auto id : {18U, 701U}) {
        require(prepare(id, {}, player).commit == Commit::Unaccepted,
                "unsupported frames reach the phase-aware router");
    }
}

} // namespace

void runSharedPlayPacketsTests() {
    using namespace packet_adapters;
    checkLegacyOptionalPackets();
    checkLegacyMinecartProjection();
    const auto registry = makeP2168EquipmentRegistry();
    checkP2168IngressPreparation(*registry.binding);
    checkP2168InventoryEgress(*registry.binding);
    const auto is_notification = [](std::uint32_t id) {
        return P2193SharedPlayNotificationBody(id) != P2193NotificationBody::Unrouted;
    };
    require(is_notification(108) && !IsP2193SharedPlayRequest(108),
            "scoreboard must remain server-owned");
    require(is_notification(100) && !IsP2193SharedPlayRequest(100)
                && !is_notification(101),
            "form open and form reply have different directions");
    require(is_notification(164) && is_notification(331),
            "checked debug presentation must use the shared notification route");
    require(is_notification(190) && !is_notification(353),
            "editor is validated and source-only matchmaking stays omitted");

    constexpr std::string_view absent("\x07\x00\x00", 3);
    constexpr std::string_view response("\x07\x01\x02[]\x00", 6);
    constexpr std::string_view cancel("\x07\x00\x01\x01", 4);
    constexpr std::string_view both("\x07\x01\x02[]\x01\x00", 7);
    for (auto body : {absent, response, cancel, both}) {
        require(ValidateP2193SharedPlayRequest(101, body), "known form optionals should forward");
        require(!ValidateP2193SharedPlayRequest(101, body.substr(0, body.size() - 1)),
                "truncated form reply should be discarded");
    }
    require(!ValidateP2193SharedPlayRequest(101, std::string_view("\x07\x00\x01\x02", 4)),
            "unknown cancel reason should be discarded");
    require(!ValidateP2193SharedPlayRequest(101, std::string_view("\x07\x00\x00\x00", 4)),
            "form reply must consume the complete body");
    require(ValidateP2193SharedPlayRequest(102, {}) && !ValidateP2193SharedPlayRequest(102, "x"),
            "server settings request must be empty");
    require(ValidateP2193SharedPlayRequest(60, std::string_view("\x03", 1))
                && !ValidateP2193SharedPlayRequest(60, std::string_view("\x04", 1))
                && !ValidateP2193SharedPlayRequest(60, std::string_view("\x83\x00", 2)),
            "difficulty is a canonical unsigned value from zero through three");
    for (auto id : {62U, 105U}) {
        require(is_notification(id)
                    && ValidateP2193SharedPlayRequest(id, std::string_view("\x0c", 1))
                    && !ValidateP2193SharedPlayRequest(id, std::string_view("\x01", 1)),
                "game type uses the supported signed enum subset in both directions");
    }
    std::string close("\x02\x25\x01", 3);
    require(ValidateP2193SharedPlayRequest(47, close), "2193 container close can name type 37");
    require(!ValidateP2168ContainerClose(close), "2168 container close must still reject type 37");
    close[1] = '\x26';
    require(!ValidateP2193SharedPlayRequest(47, close), "2193 cannot name type 38");
    close[1] = '\x25';
    close[2] = '\x02';
    require(!ValidateP2193SharedPlayNotification(47, close), "container close flag must be canonical");
    require(ValidateP2193SharedPlayNotification(46, std::string_view("\x02\x25\x00\x00\x00\x00", 6))
                && !ValidateP2193SharedPlayNotification(46, std::string_view("\x02\x26\x00\x00\x00\x00", 6)),
            "container open must require a target container kind");
    require(ValidateP2193SharedPlayNotification(307, std::string_view("\x0c\x06\x00\x06\x06", 5))
                && !ValidateP2193SharedPlayRequest(307, std::string_view("\x0e\x06\x00\x06\x06", 5)),
            "inventory options must preserve the shared enum bounds");
    std::string effect("\x01\x01\x4a\x02\x01\x04\x00\x01", 8);
    require(ValidateP2193SharedPlayNotification(28, effect), "effect 37 should be delivered");
    effect[2] = '\x4c';
    require(!ValidateP2193SharedPlayNotification(28, effect), "effect 38 has no 2193 representation");
    effect[2] = '\x02';
    effect[1] = '\x04';
    require(!ValidateP2193SharedPlayNotification(28, effect), "unknown effect operations should be omitted");

    auto sound = std::string("\x04step", 5) + std::string(12, '\0') +
        std::string("\x01\0\0\0", 4) + std::string(8, '\xff') + '\0';
    require(ValidateP2193SharedPlayRequest(123, sound)
                && ValidateP2193SharedPlayNotification(123, sound),
            "an unbound, verified movement sound should pass both directions");
    sound[sound.size() - 9] = '\x21';
    require(!ValidateP2193SharedPlayRequest(123, sound)
                && ValidateP2193SharedPlayNotification(123, sound),
            "a client cannot attach another actor's sound identity");
    sound[17] = '\x04';
    require(!ValidateP2193SharedPlayNotification(123, sound),
            "a block or item dependent sound extra needs projection evidence");

    const auto block = std::string(3, '\0') + std::string("\x0a\0\x03\0\x02\0", 6);
    require(ValidateP2193BlockActorData(block), "an ordinary network NBT compound should pass");
    auto unknown = block;
    unknown[5] = '\x0c';
    require(!ValidateP2193BlockActorData(unknown), "native block NBT rejects tag 12");
    const auto long_list = std::string(3, '\0') + std::string("\x0a\0\x09\0\x0c\0\0", 7);
    require(!ValidateP2193BlockActorData(long_list), "native block NBT also rejects empty tag-12 lists");

    constexpr char sleeping[] = "\x92\x99\x01\x03\x0b" "ableToSleep" "\x02\x03\x14"
                                "overworldPlayerCount" "\x02\x03\x13" "sleepingPlayerCount" "\x02\0";
    const std::string_view sleeping_body(sleeping, sizeof(sleeping) - 1);
    std::string notification(sleeping_body);
    require(PrepareP2193WorldContentNotification(124, notification) && notification == sleeping_body,
            "a validated SleepingPlayers event keeps the native bare NBT body");

    using EventStatus = LegacyLevelEventStatus;
    std::string oversized_event(1024U * 1024U + 1, '\0');
    require(InspectP2225LegacyLevelEventGeneric(oversized_event) == EventStatus::kUnsupported,
            "unknown event IDs have no inspection budget");
    oversized_event.replace(0, 4, "\x92\x99\x81\0", 4);
    require(InspectP2225LegacyLevelEventGeneric(oversized_event) == EventStatus::kMalformed,
            "a malformed event ID takes precedence over body size");
    oversized_event.replace(0, 3, "\xd4\x1f\0", 3);
    require(InspectP2225LegacyLevelEventGeneric(oversized_event) == EventStatus::kTooLarge,
            "BlockExplosion uses the full body size for its own budget");
    oversized_event.resize(1025);
    require(InspectP2225LegacyLevelEventGeneric(oversized_event) == EventStatus::kMalformed,
            "BlockExplosion checks the bare NBT end below its own budget");
    oversized_event.replace(0, 3, sleeping, 3);
    require(InspectP2225LegacyLevelEventGeneric(oversized_event) == EventStatus::kTooLarge,
            "SleepingPlayers uses its smaller budget including the event ID");

    auto map = std::string(8, '\0') + std::string("\x01\x01\x02\0\0\0\0\0", 8)
             + std::string("\x01\x01\x1d", 3) + std::string(13, '\0');
    require(ValidateP2193Map(map), "2193 should accept Other and the marker added after 2168");
    std::string old_map;
    require(ConvertP2225MapToP2168(map, old_map) == P2168MapStatus::kProjectedMarkers
                && old_map[18] == 7 && map[18] == 29,
            "the 2168 and 2193 marker policies must remain independent");
    map[18] = '\x1e';
    require(!ValidateP2193Map(map), "unknown map marker must be refused");

}

} // namespace magicstar::tests
