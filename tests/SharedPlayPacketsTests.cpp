#include "fixtures/ChestMinecartAddActor.h"
#include "fixtures/GrindstoneRequest.h"
#include "fixtures/SeatedPlayer.h"
#include "MagicStar/PacketAdapters/Common/InventoryFeedbackObservation.h"
#include "MagicStar/PacketAdapters/P1001/P1001Ingress.h"
#include "MagicStar/PacketAdapters/P2168/P2168Actor.h"
#include "MagicStar/PacketAdapters/P2168/P2168Ingress.h"
#include "MagicStar/PacketAdapters/P2168/P2168InventoryEgress.h"
#include "MagicStar/PacketAdapters/P2168/P2168ItemRegistry.h"
#include "MagicStar/PacketAdapters/P2193/P2193Ingress.h"
#include "MagicStar/PacketAdapters/P2193/P2193SharedPlay.h"
#include "MagicStar/PacketAdapters/P2193/P2193WorldContent.h"
#include "MagicStar/PacketAdapters/P2193/P2193WorldEgress.h"
#include "MagicStar/PacketAdapters/P2225/P2225AddActor.h"
#include "MagicStar/PacketAdapters/P2225/P2225AddItemActor.h"
#include "MagicStar/PacketAdapters/P2168/P2168Map.h"
#include "MagicStar/PacketAdapters/P2225/P2225LegacyLevelEvent.h"
#include "MagicStar/Runtime/P2168InventoryBootstrap.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace magicstar::tests {
namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkP2193BiomeCatalogues() {
    using namespace packet_adapters;
    const auto route = DescribeP2193WorldPacket(122);
    const auto digest = [](std::string_view body) -> std::optional<std::string> {
        if (body.front() == 'a') return "6c444ef1401a2a7f0dcd1de4eb744b9235b8bd578035f626562e48f732a0fb69";
        if (body.front() == 'b') return "c51ab95599555250169fc93ba1b62a107e2bc90b046d01efc97335ab1a200717";
        return std::string(64, '0');
    };
    for (char variant : {'a', 'b'}) {
        const std::string body(7667, variant);
        const auto sent = PrepareP2193WorldPayload(route, body, {.digest = digest});
        require(sent.disposition == P2193WorldSendDisposition::Forward && sent.bytes == body,
                "known biome catalogues must retain their original bytes");
    }
    for (const auto& body : {std::string(7667, 'x'), std::string(7666, 'b'), std::string(7668, 'a')}) {
        require(PrepareP2193WorldPayload(route, body, {.digest = digest}).disposition ==
                    P2193WorldSendDisposition::Reject, "unknown or incorrectly sized biome catalogue");
    }
}

void checkLegacyOptionalPackets() {
    using namespace packet_adapters;
    using Commit = P2168IngressCommit;
    using Gate = P2193IngressGate;
    for (const auto id : {30U, 31U, 33U, 36U, 44U, 144U, 147U, 322U}) {
        require(ClassifyP2193IngressRequest(id).gate == Gate::SpawnedWorld &&
                ClassifyP2193IngressRequest(id | 0x400U).gate == Gate::Discard,
                "2193 early gameplay cannot enter world processing before spawn");
    }
    for (const auto id : {45U, 69U, 113U, 175U, 312U})
        require(ClassifyP2193IngressRequest(id).gate == Gate::World,
                "2193 spawn controls must remain available during loading");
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

void checkLevelSoundProjection() {
    using namespace packet_adapters;
    using namespace std::string_view_literals;
    using Egress = P2168SoundEgressStatus;
    const auto sound = [](std::string_view name, std::uint32_t bits) {
        std::string body(1, static_cast<char>(name.size()));
        body.append(name).append("\0\0\x80\xbf\0\0\x80\x3f\0\0\0\0"sv);
        wire::appendVarUInt32(body, (bits & 0x80000000U) ? ~(bits * 2) : bits * 2);
        body.append("\3abc\1\0\1\2\3\4\5\6\7\10\1"sv).append(12, '\0');
        return body;
    };
    require(P2193SharedPlayNotificationBody(123) == P2193NotificationBody::ProjectLevelSound,
            "2193 must send the projected level sound body");
    const auto projected = [](const std::string& source, const std::string& expected) {
        std::string p2168 = "unchanged";
        auto p2193 = source;
        require(PrepareP2168SoundEgress(123, source, p2168) == Egress::Converted && p2168 == expected &&
                    PrepareP2193LevelSoundNotification(p2193) && p2193 == expected,
                "level sound must change only the signed block ID and retain the optional tail");
    };
    const auto omitted = [](const std::string& source, Egress expected) {
        std::string p2168 = "unchanged";
        auto p2193 = source;
        require(PrepareP2168SoundEgress(123, source, p2168) == expected && p2168 == "unchanged" &&
                    !PrepareP2193LevelSoundNotification(p2193) && p2193 == source,
                "invalid or unsupported level sounds must leave the destination untouched");
    };
    constexpr auto stone = 0x80310e21U;
    for (auto name : {"item.use.on", "hit", "step", "break", "place"}) {
        for (auto value : {0U, 0xffffffffU, stone}) {
            const auto shared = sound(name, value);
            projected(shared, shared);
        }
        const auto source = sound(name, 608930726U);
        require(!ValidateP2193SharedPlayNotification(123, source),
                "validation alone cannot authorize sending an unprojected block ID");
        projected(source, sound(name, 2740383245U));
        projected(sound(name, 0x008b345cU), sound(name, 0xa356ee0dU)); // VarInt grows by one byte.
        omitted(sound(name, 1U), Egress::Omitted);
        omitted(sound(name, 0x085ac494U), Egress::Omitted); // Terrain-only alias.
    }
    const auto state = sound("step", 0x00d34ffbU);
    std::string mapped;
    auto preserved = state;
    require(PrepareP2168SoundEgress(123, state, mapped) == Egress::Converted &&
                mapped == sound("step", 0xf8fee146U) &&
                PrepareP2193LevelSoundNotification(preserved) && preserved == state,
            "the same state requires a replacement on 2168 and retains its ID on 2193");
    const auto splash = sound("splash", stone);
    projected(splash, splash);
    for (auto value : {0U, 24U, 0x0f18U, 0x1000U, 0x1318U, 0x1400U, 0x1918U}) {
        const auto note = sound("note", value);
        projected(note, note);
    }
    for (auto value : {25U, 0x1319U, 0x1a00U, 0xfffffffeU, stone})
        omitted(sound("note", value), Egress::Omitted);
    auto truncatedNote = sound("note", 0x1418U);
    truncatedNote.pop_back();
    omitted(truncatedNote, Egress::Rejected);
    omitted(sound("jump", stone), Egress::Omitted);
    omitted(sound("undefined", 0), Egress::Omitted);
    omitted(sound("unregistered", 0), Egress::Omitted);
    for (auto name : {"dash_ready", "step_sand"}) {
        auto restricted = sound(name, 0);
        std::string p2168;
        require(!PrepareP2193LevelSoundNotification(restricted) &&
                    PrepareP2168SoundEgress(123, restricted, p2168) == Egress::Converted && p2168 == restricted,
                "per-version sound name exclusions must remain independent");
    }
    auto invalid = sound("step", stone);
    omitted(invalid + '\0', Egress::Rejected);
    invalid.pop_back();
    omitted(invalid, Egress::Rejected);

    const auto step = std::string("\4step"sv) + std::string(12, '\0');
    const auto tail = std::string(3, '\0') + std::string(8, '\xff') + '\0';
    const auto unbound = step + '\1' + tail;
    const auto clientSound = [&](std::string_view name, std::uint32_t bits) {
        std::string request(1, static_cast<char>(name.size()));
        request.append(name).append(12, '\0');
        wire::appendVarUInt32(request, (bits & 0x80000000U) ? ~(bits * 2) : bits * 2);
        return request + tail;
    };
    const auto accepted = [](const std::string& request, bool expected) {
        require(ValidateP1001GameplayRequest(123, std::string(1, 123) + request, request, 12) == expected &&
                ValidateP2168PlayerRequest(123, request, 12) == expected &&
                ValidateP2193SharedPlayRequest(123, request) == expected,
                "unexpected client sound status for shared, substituted or actor-bound state");
    };
    accepted(unbound, true);
    accepted(clientSound("note", 0x1418U), false);
    accepted(clientSound("note", 12U), false);
    for (auto name : {"item.use.on", "hit", "step", "break", "place"}) {
        auto request = clientSound(name, stone);
        accepted(request, true);
        accepted(request + '\0', false);
        request[request.size() - 9] = 12;
        accepted(request, false);
        accepted(clientSound(name, 1U), false);
        accepted(clientSound(name, 608930726U), false);
        accepted(clientSound(name, 0x085ac494U), false);
    }
    accepted(clientSound("jump", stone), false);
    const auto only2193 = clientSound("step", 0x00d34ffbU);
    require(ValidateP2193SharedPlayRequest(123, only2193) && !ValidateP2168PlayerRequest(123, only2193, 12),
            "state is unchanged on 2193 but has a different hash on 2168");

    auto full = step + "\xb8\xd1\xd9\x08"; // 0x008b345c grows to a five-byte VarInt.
    const auto entitySize = static_cast<std::uint32_t>(kP2225SoundBodyBudget - full.size() - 3 - 11);
    wire::appendVarUInt32(full, entitySize);
    full.append(entitySize, 'a').append(11, '\0');
    omitted(full, Egress::Omitted);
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

void checkDroppedItems(const packet_adapters::P2168ItemBinding& binding) {
    using namespace packet_adapters;
    using Status = P2225ActorDataConversionStatus;
    const auto drop = [](int id, std::uint32_t block = 0) {
        auto item = fixtures::equipmentItem(id);
        std::string code;
        wire::appendVarUInt32(code, block);
        item.replace(7, 1, code);
        return std::string("\2\3", 2) + item + std::string(24, '\0') + std::string("\1\2\2\2\x0a\1", 6);
    };
    const auto to2168 = [&](std::string_view body, std::string& target) {
        return ConvertP2225AddItemActorToP2168(body, target, binding);
    };
    const auto check = [&](auto convert, const std::string& hidden) {
        std::string output = "unchanged";
        require(convert(hidden, output) == Status::Omitted && output == "unchanged",
                "a valid unavailable drop must not be sent as air or reject the recipient");
        for (std::size_t n = 0; n < hidden.size(); ++n)
            require(convert(std::string_view(hidden).substr(0, n), output) == Status::Malformed &&
                        output == "unchanged", "incomplete drop reported as an omission");
        for (const auto& invalid : {hidden + 'x', hidden.substr(0, hidden.size() - 1) + '\2'})
            require(convert(invalid, output) == Status::Malformed && output == "unchanged",
                    "invalid fishing trailer accepted for an unavailable drop");
        auto zeroCount = hidden;
        zeroCount[4] = 0;
        require(convert(zeroCount, output) == Status::Unsupported &&
                    convert(drop(791, 0xffffffffU), output) == Status::Unsupported && output == "unchanged",
                "unknown block or invalid stack was hidden by the drop fallback");
        require(convert(drop(883), output) == Status::Converted && output != "unchanged",
                "visible drop lost after an unavailable one");
    };
    check(to2168, drop(791));
    check(to2168, drop(-1251, 0x1afbb42cU));
    check(convertP2225AddItemActorToP1001, drop(1, 0x002ddf5eU));
    std::string output = "unchanged";
    require(to2168(drop(32767, 0x1afbb42cU), output) == Status::Unsupported &&
                to2168(drop(32767), output) == Status::Unsupported && output == "unchanged",
            "unknown item hidden by an unavailable block state");
    require(convertP2225AddItemActorToP1001(drop(791), output) == Status::Converted,
            "one observer's registry must not filter a drop for another");
    const auto exactBlock = drop(1, 0x002ddf5eU);
    require(to2168(exactBlock, output) == Status::Converted && output == exactBlock,
            "block omitted for 1001 should remain visible to 2168");

    // Leave the block ID unset so every registry decision is tested in isolation.
    std::size_t omitted = 0;
    for (const auto& fact : detail::kP2168ItemRegistryFacts) {
        const auto body = drop(fact.source_id);
        output = "unchanged";
        const auto status = to2168(body, output);
        if (fact.target_id) {
            require(status == Status::Converted && output == body,
                    "an advertised drop must use its published network ID");
        } else {
            require(status == Status::Omitted && output == "unchanged",
                    "an unavailable drop escaped the receiving registry");
            ++omitted;
        }
    }
    require(omitted == detail::kP2168ItemRegistrySourceOnlyCount, "incomplete dropped item catalogue");
}

void checkP2168InventoryEgress(const packet_adapters::P2168PreparedItemRegistry& registry) {
    using namespace packet_adapters;
    using Status = P2168InventoryStatus;
    const auto& binding = *registry.binding;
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
    struct SavedInventory {
        std::uint32_t id;
        std::string native;
        std::string_view body() const noexcept { return native; }
    };
    using Bootstrap = P2168InventoryBootstrap<SavedInventory, P2168ItemBinding>;
    using Delivery = P2168InventoryDelivery;
    Bootstrap bootstrap;
    Bootstrap::BindingPtr selected;
    const auto route = [&](std::uint32_t id, std::string_view native) {
        auto saved = std::make_unique<SavedInventory>(id, std::string(native));
        return bootstrap.route(ConvertP2168BootstrapInventory(id, native, body), saved, selected);
    };
    require(route(148, decisions) == Delivery::kImmediate && body == expected && !selected,
            "stack responses can add 2168 markers before the registry arrives");
    constexpr std::string_view unsupported("\1\104\15\0", 4);
    require(route(148, decisions.substr(0, 7)) == Delivery::kRejected &&
                ConvertP2168BootstrapInventory(148, unsupported, body) == Status::Unsupported &&
                ConvertP2168BoundInventory(148, unsupported, body, binding) == Status::Unsupported && body == expected,
            "truncated and unsupported stack responses must leave the output unchanged");
    require(route(49, emptyInventory) == Delivery::kDeferred && route(148, decisions) == Delivery::kDeferred &&
                bootstrap.beginRegistrySend(), "a stack response must wait behind pending content");
    const auto batch = std::get<Bootstrap::Batch>(bootstrap.advanceRegistrySend(registry.binding));
    const auto project = [&](const SavedInventory& saved, std::string_view expectedBody) {
        std::string target;
        return ConvertP2168BoundInventory(saved.id, saved.body(), target, binding) == Status::Converted &&
               target == expectedBody;
    };
    require(batch.size() == 2 && batch[0]->id == 49 && project(*batch[0], emptyInventory) &&
                batch[1]->id == 148 && project(*batch[1], expected) && batch[1]->body() == decisions,
            "drain the original content and response in order and project each body exactly once");
    const auto observed = ReadInventoryResponseObservation(batch[1]->body());
    require(observed && observed->captured == 2 && observed->entries[0].request_id == -7 &&
                observed->entries[0].status == 1 && observed->entries[1].request_id == -8 &&
                observed->entries[1].status == 0, "observe the original 2225 decisions after projection");
    require(route(148, decisions) == Delivery::kDeferred && !selected,
            "a response arriving while the registry drains cannot overtake that batch");
    const auto tail = std::get<Bootstrap::Batch>(bootstrap.advanceRegistrySend(registry.binding));
    require(tail.size() == 1 && project(*tail[0], expected) &&
                std::holds_alternative<Bootstrap::Published>(bootstrap.advanceRegistrySend(registry.binding)),
            "reentrant responses must project before publication");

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
    const auto open = std::string_view("\6\0\0", 3);
    require(prepare(33, open, {}).commit == Commit::Discard &&
                prepare(33, open, {12, {}, {}}).commit == Commit::Discard &&
                prepare(33 | 0x400U, open, player).commit == Commit::Discard &&
                prepare(33, std::string_view("\6\15\0", 3), player).commit == Commit::Discard &&
                prepare(33, open, player).commit == Commit::BoundPlayer &&
                prepare(33, std::string_view("\6\14\0", 3), player).commit == Commit::BoundPlayer &&
                prepare(33, std::string_view("\4\15\0", 3), player).commit == Commit::BoundPlayer,
            "2168 Interact must wait for the bound player without rejecting a pending login");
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
    checkP2193BiomeCatalogues();
    checkLegacyOptionalPackets();
    checkLevelSoundProjection();
    checkLegacyMinecartProjection();
    const auto registry = makeP2168EquipmentRegistry();
    {
        using fixtures::equipmentItem;
        using Status = P2168InventoryStatus;
        const auto& binding = *registry.binding;
        std::string target;
        const auto held = '\5' + equipmentItem(791) + std::string("\3\3\0", 3);
        require(P2225MobEquipmentToP2168(held, target, binding, 42) == Status::Converted &&
                target == '\5' + equipmentItem(0) + held.substr(20) &&
                P2225MobEquipmentToP2168(held, target, binding, 5) == Status::Unsupported &&
                P2225MobEquipmentToP2168(held, target, binding) == Status::Unsupported &&
                P2225MobEquipmentToP2168(held + 'x', target, binding, 42) == Status::Malformed,
                "2168 may clear only a remote unsupported held item");
        const auto armor = '\5' + equipmentItem(883) + equipmentItem(791) + std::string(24, '\0');
        require(P2225MobArmourEquipmentToP2168(armor, target, binding, 42) == Status::Converted &&
                target == '\5' + equipmentItem(883) + std::string(32, '\0'), "2168 lost adjacent equipment");
        require(ConvertP2225AddPlayerToP2168(fixtures::playerWithBlockSeat(fixtures::blockSeat(1), 791),
                    target, binding) == P2225ActorDataConversionStatus::Converted &&
                target == fixtures::playerWithBlockSeat({}, 0), "2168 must keep the player with a newer item");
    }
    checkP2168IngressPreparation(*registry.binding);
    checkP2168InventoryEgress(registry);
    checkDroppedItems(*registry.binding);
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
    require(P2193SharedPlayNotificationBody(130) == P2193NotificationBody::Validate &&
                ValidateP2193SharedPlayNotification(130, std::string_view("\x25\0\0\0", 4)) &&
                !ValidateP2193SharedPlayNotification(130, std::string_view("\x26\0\0\0", 4)) &&
                !ValidateP2193SharedPlayNotification(130, std::string_view("\x25\0\0", 3)) &&
                !ValidateP2193SharedPlayNotification(130, std::string_view("\x25\0\0\0\0", 5)),
            "screen animations must match the same effect table and exact width as native play permits");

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
