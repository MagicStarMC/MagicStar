#include "MagicStar/PacketAdapters/P944/P944Actor.h"
#include "MagicStar/PacketAdapters/P2225/P2225LocatorBar.h"
#include "MagicStar/PacketAdapters/P944/P944AvailableCommands.h"
#include "MagicStar/PacketAdapters/P944/P944ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P944/P944Gameplay.h"
#include "MagicStar/PacketAdapters/P944/P944Input.h"
#include "MagicStar/PacketAdapters/P944/P944Inventory.h"
#include "MagicStar/PacketAdapters/P944/P944InitialWorld.h"
#include "MagicStar/PacketAdapters/P944/P944Prediction.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975LevelEvent.h"
#include "MagicStar/ProtocolRegistry.h"
#include "MagicStar/Runtime/IngressConnections.h"
#include "fixtures/ChestMinecartAddActor.h"

#include <stdexcept>

namespace magicstar::tests {
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string bytes(std::initializer_list<unsigned> values) {
    std::string result;
    for (unsigned value : values) result.push_back(static_cast<char>(value));
    return result;
}

void checkEarlyBlockStateProjection() {
    using namespace packet_adapters;
    const auto breakParticle = [](unsigned event, std::uint32_t hash) {
        std::string body;
        wire::appendVarUInt32(body, event * 2);
        body.append(12, '\0');
        wire::appendVarUInt32(body, (hash << 1) ^ (0U - (hash >> 31)));
        return body;
    };
    const auto noItem = [](auto) -> std::optional<std::int16_t> { return std::nullopt; };
    for (const int protocol : {685, 686, 712, 860}) {
        const auto project = SelectLegacyBlockProjector(protocol);
        // Dirt, coarse dirt, and red sand are separate names from 712 onward.
        for (const auto [source, early] : {std::pair{0x824eef86U, 0x680b9126U}, {0x70512e81U, 0x4bda7708U},
                                          {0xfc03c553U, 0xa6ca8193U}}) {
            const auto target = protocol <= 686 ? early : source;
            require(project(source) == target && detail::LegacyTerrainProjector(protocol)(source) == target,
                    "legacy block state differs between terrain and exact projection");
            for (const unsigned event : {2001U, 2021U}) {
                std::string body;
                require(ConvertP2225LevelEventForLegacy(breakParticle(event, source), body, project, noItem) ==
                            P975LevelEventStatus::Converted && body == breakParticle(event, target),
                        "break particle did not use the client's block state");
            }
        }
        require(!project(0), "unknown block accepted as an exact state");
        // The old default and smooth stonebrick states both become stone_bricks.
        if (protocol <= 686) {
            require(!project(0x758d837dU), "ambiguous legacy stonebrick guessed");
            require(detail::LegacyTerrainProjector(protocol)(0x758d837dU) == 0xb5789239U,
                    "legacy stone bricks lost their display state");
        }
    }
}

void checkLegacyPrediction() {
    using namespace packet_adapters;
    using Route = P975ClientRoute;
    const auto fields = bytes({0,0,128,63, 0,0,0,64, 0,0,64,64, 0,0,128,64, 0,0,160,64,
                               0,0,192,64, 0,0,224,64, 0,0,0,65, 0,0,16,65});
    const auto defaults = bytes({0,0,128,63, 0,0,0,0, 0,0,128,63});
    const auto flag = [](unsigned bit) {
        return std::string(bit / 7, '\x80') + static_cast<char>(1U << (bit % 7));
    };
    for (const int protocol : kP121SupportedProtocols) {
        require(ClassifyP121ClientPacket(protocol, 322) == (protocol < 776 ? Route::Discard : Route::SpawnedWorld) &&
                ClassifyP121ClientPacket(protocol, 322 | 1024) == Route::Discard, "prediction route changed");
    }
    for (int protocol : {924, 944, 975})
        require(ClassifyP975ClientPacket(protocol, 322) == Route::SpawnedWorld &&
                ClassifyP975ClientPacket(protocol, 322 | 1024) == Route::Discard, "prediction subclient admitted");
    std::string out;
    for (const auto [protocol, width] : {std::pair{776,120}, {786,123}, {800,124}, {818,125}, {819,125},
             {827,125}, {844,126}, {859,126}, {860,126}, {898,127}, {924,127}, {944,127}}) {
        const auto tail = protocol == 776 ? bytes({13}) : bytes({13,1});
        for (const auto& flags : {bytes({0}), bytes({8}), flag(width - 1)}) {
            const auto old = flags + fields + tail;
            const auto expected = flags + fields + defaults + bytes({13, protocol == 776 ? 0U : 1U});
            require(ConvertLegacyPredictionToP2225(protocol, old, out) && out == expected,
                    "prediction lost movement, actor ID or flying state");
            for (std::size_t n = 0; n < old.size(); ++n)
                require(!ConvertLegacyPredictionToP2225(protocol, std::string_view(old).substr(0, n), out) &&
                        out == expected, "truncated prediction changed output");
        }
        const auto reject = [&](const std::string& body) {
            out = "unchanged";
            require(!ConvertLegacyPredictionToP2225(protocol, body, out) && out == "unchanged",
                    "invalid prediction admitted or changed output");
        };
        reject(flag(width) + fields + tail);
        reject(bytes({128,0}) + fields + tail);
        reject(bytes({0}) + fields + tail + '\0');
        reject(bytes({0}) + fields + bytes({13,2}));
        reject(bytes({0}) + fields + bytes({128,0}) + (protocol == 776 ? "" : "\1"));
        for (int i = 0; i < 9; ++i) {
            auto invalid = fields;
            invalid.replace(i * 4, 4, bytes({0,0,128,127}));
            reject(bytes({0}) + invalid + tail);
        }
    }
    const auto vehicle = fields + defaults + bytes({129,1,0});
    require(ValidateP2225MovementPredictionSyncBody<130>(flag(129) + vehicle) &&
            !ValidateP2225MovementPredictionSyncBody<130>(flag(130) + vehicle) &&
            !ValidateP2225MovementPredictionSyncBody<130>(bytes({0}) + fields + bytes({13,1})) &&
            !ConvertLegacyPredictionToP2225(975, bytes({0}) + fields + bytes({13,1}), out) &&
            !ConvertLegacyPredictionToP2225(766, bytes({0}) + fields + bytes({13,1}), out),
            "legacy prediction crossed native layout boundary");
}

void checkLegacyActorEvents() {
    using namespace packet_adapters;
    for (const auto [protocol, last] : {std::pair{685, 78U}, {844, 78U}, {859, 79U}, {860, 79U},
                                        {898, 80U}, {924, 80U}, {944, 80U}}) {
        std::string output;
        const auto project = [&](std::string_view body) {
            output = "sentinel";
            return ProjectP2225ActorEventToP944(body, output, nullptr, protocol);
        };
        for (unsigned event = 78; event <= 81; ++event) {
            const auto packet = bytes({1, event, 0});
            require(project(packet + '\0') == (event <= last) && output == (event <= last ? packet : "sentinel"),
                    "legacy actor event crossed the target enum boundary");
        }
        require(!project(bytes({1, 2, 68, 0})) && !project(bytes({1, 2, 1, 0})) &&
                project(bytes({1, 57, 0, 0})) &&
                output == bytes({1, 57, 0}) && !project(bytes({1, 57, 2, 0})) &&
                !project(bytes({1, last, 2, 0})) && !project(bytes({1, last, 0, 1}) + std::string(12, '\0')) &&
                output == "sentinel", "legacy actor event bypassed payload or position validation");
    }
    const auto location = bytes({0,0,128,63, 0,0,0,192, 0,0,64,64});
    const auto hurt = bytes({130,1,2,4});
    std::string output;
    const auto reject = [&](std::string_view body) {
        output = "sentinel";
        require(!ProjectP2225ActorEventToP944(body, output) && output == "sentinel",
                "invalid or non-Hurt position changed the recipient body");
    };
    for (unsigned cause = 0; cause <= 33; ++cause) {
        const auto event = bytes({130, 1, 2, cause * 2});
        const auto positioned = event + '\1' + location;
        require(ProjectP2225ActorEventToP944(event + '\0', output) && output == event &&
                ProjectP2225ActorEventToP944(positioned, output) && output == event,
                "Hurt must retain runtime and cause without the newer position");
        require(ProjectActorEvent(positioned, output, ActorEventPosition::Optional,
                    [](auto) { return std::optional<std::int16_t>{}; }, p975_gameplay::actorEvent) &&
                output == positioned, "975 lost its explicit damage position");
    }
    for (std::size_t n = 0; n < location.size(); ++n) reject(hurt + '\1' + location.substr(0, n));
    for (const unsigned at : {0, 4, 8}) {
        for (const auto& invalid : {bytes({0,0,128,127}), bytes({0,0,192,127})}) {
            auto point = location;
            point.replace(at, 4, invalid);
            reject(hurt + '\1' + point);
        }
    }
    reject(hurt + '\2' + location);
    reject(hurt + '\1' + location + '\0');
    for (const auto& prefix : {bytes({0,2,4}), bytes({1,2,68}), bytes({1,2,1}), bytes({1,57,0}), bytes({1,1,0})})
        reject(prefix + '\1' + location);
}

void checkLocatorBar() {
    using namespace packet_adapters;
    const std::string handle(16, 'h');
    std::string output;
    const auto optional = [](bool present, std::string value) {
        return present ? '\1' + value : std::string(1, '\0');
    };
    std::string full;
    for (unsigned mask = 0; mask < 128; ++mask) {
        for (unsigned action = 0; action < 4; ++action) {
            const auto path = "textures/ui/locator_bar_dot_" + std::to_string(action);
            const auto position = optional(mask & 1, bytes({1})) +
                optional(mask & 2, std::string(12, '\0') + bytes({4}));
            const auto tail = optional(mask & 16, bytes({1, 2, 3, 4})) + optional(mask & 32, bytes({0})) +
                optional(mask & 64, bytes({0x81, 1})) + bytes({action});
            const auto source = handle + bytes({63, 0, 0, 0}) + position +
                optional(mask & 4, static_cast<char>(path.size()) + path) +
                optional(mask & 8, std::string(8, '\0')) + tail;
            const auto expected = handle + bytes({31, 0, 0, 0}) + position +
                optional(mask & 4, bytes({action + 2, 0, 0, 0})) + tail;
            require(ValidateP2225LocatorBar('\1' + source) &&
                    ConvertP2225LocatorBarToP944('\2' + source + source, output) &&
                    output == '\2' + expected + expected, "944 waypoint fields or group order changed");
            full = '\1' + source;
        }
    }
    for (auto [flag, expected] : {std::pair{1, 1}, {2, 2}, {4, 4}, {8, 0}, {16, 8}, {32, 16}}) {
        const auto source = '\1' + handle + static_cast<char>(flag) + std::string(11, '\0');
        require(ConvertP2225LocatorBarToP944(source, output) &&
                output == '\1' + handle + static_cast<char>(expected) + std::string(10, '\0'),
                "944 locator update bit shifted incorrectly");
    }
    const auto custom = '\1' + handle + bytes({63, 0, 0, 0, 1, 1, 0, 1, 3}) + "mod" +
                        bytes({0, 0, 0, 0, 3});
    require(ConvertP2225LocatorBarToP944(custom, output) &&
            output == '\1' + handle + bytes({27, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 3}),
            "unknown texture must preserve unrelated state without inventing an ID");
    const auto reject = [&](std::string_view source) {
        output = "sentinel";
        require(!ValidateP2225LocatorBar(source) && !ConvertP2225LocatorBarToP944(source, output) &&
                output == "sentinel", "malformed waypoint list was published");
    };
    for (std::size_t n = 0; n < full.size(); ++n) reject(std::string_view(full).substr(0, n));
    reject(full + 'x');
    auto invalid = full;
    invalid[21] = 2;
    reject(invalid);
    invalid = full;
    invalid.back() = 4;
    reject(invalid);
    require(ConvertP2225LocatorBarToP944(bytes({0}), output) && output == bytes({0}), "empty locator list");
}
}

void runP944CodecTests() {
    using namespace packet_adapters;
    checkLocatorBar();
    checkEarlyBlockStateProjection();
    checkLegacyPrediction();
    checkLegacyActorEvents();
    require(ProtocolRegistry{}.isEnabled(944) == (backend::kProtocol == 944), "944 escaped the canary gate");
    require(!OwnsLatestIngress(944, LatestLoginState::None) && OwnsLatestIngress(944, LatestLoginState::Forwarded),
            "944 route took ownership before admission");
    require(detail::kP944ActorNames.size() == 135 && IsP944VanillaActor("minecraft:zombie") &&
            IsP944VanillaActor("minecraft:xp_orb") && IsP944VanillaActor("minecraft:chest_minecart") &&
            !IsP944VanillaActor("minecraft:sulfur_cube"), "944 vanilla actor directory mismatch");
    detail::StartGameCursor directory(std::string_view(detail::kP944ActorDirectory, sizeof(detail::kP944ActorDirectory) - 1));
    require(detail::ReadNetworkNbtCompound(directory) && directory.finished(), "944 actor directory is invalid NBT");

    std::size_t strictHoles = 0;
    for (const auto& row : detail::kP944BlockProjectionRows) {
        require(ProjectP2225TerrainToP944(row.source).has_value(), "944 source state has no terrain display");
        if (!ProjectP2225BlockToP944(row.source)) ++strictHoles;
    }
    require(strictHoles == 3339 && !ProjectP2225TerrainToP944(0), "944 display fallback leaked into strict projection");

    std::string output = "sentinel";
    const auto actor = fixtures::kChestMinecartAddActor;
    require(ConvertP2225ActorToP944(13, actor, output, nullptr) == P2225ActorDataConversionStatus::Converted,
            "944 dropped a vanilla minecart with newer metadata");
    require(output.size() < actor.size(), "944 retained the source-only spawn tail");
    output = "sentinel";
    require(ConvertP2225ActorToP944(13, actor.substr(0, actor.size() - 1), output, nullptr) ==
            P2225ActorDataConversionStatus::Malformed && output == "sentinel", "944 accepted a truncated entity");
    require(ProjectP2225ActorEventToP944(bytes({1, 2, 4, 0}), output) && output == bytes({1, 2, 4}),
            "944 actor event still has the newer optional position flag");
    std::uint32_t symbol = 0;
    require(detail::ProjectP944CommandSymbol(0x100059, symbol) && symbol == 0x100056 &&
            !detail::ProjectP944CommandSymbol(0x100056, symbol) && !detail::ProjectP944CommandSymbol(0x100004, symbol),
            "944 command parameter mapping disagrees with the effective target serializer");

    const auto cacheFreeSlot = bytes({120, 0, 0, 0}) + std::string(8, '\0');
    require(ConvertP2225InventorySlotToP944(cacheFreeSlot, output, nullptr) == P944InventoryStatus::Converted &&
            output == bytes({120, 0, 0, 0, 0, 0}), "944 armor slot needs the observed empty container");
    output = "sentinel";
    require(ConvertP2225InventorySlotToP944(bytes({3, 0, 0, 0}) + std::string(8, '\0'), output, nullptr) ==
            P944InventoryStatus::Unsupported && output == "sentinel", "944 guessed an absent container");
    require(ConvertP944TransactionBodyToP2225(bytes({0, 0, 0}), output, {}) == P944InventoryStatus::Converted &&
            output == bytes({0, 0, 0, 0}), "944 normal transaction header differs from native");
    require(ConvertP944SubChunkRequestToP2225(bytes({175, 1, 0, 2, 4, 6, 1, 0, 0, 0, 0, 1, 0}), output) ==
            P2225ChunkConversionStatus::Converted &&
            output == bytes({175, 1, 0, 1, 0, 1, 0, 1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0}),
            "944 signed-center SubChunk request was not rewritten");
}
} // namespace magicstar::tests
