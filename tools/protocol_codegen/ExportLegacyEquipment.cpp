// Run in a scratch directory with the pinned native 2225 ItemRegistry body.
#define NOMINMAX
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/PacketAdapters/Common/LegacyOffhandFeedback.h"
#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/PacketAdapters/P944/P944Actor.h"
#include "MagicStar/PacketAdapters/P944/P944Input.h"
#include "MagicStar/PacketAdapters/P944/P944Inventory.h"
#include "MagicStar/PacketAdapters/P975/P975Actor.h"
#include "MagicStar/PacketAdapters/P975/P975Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975NativeBootstrap.h"
#include "MagicStar/PacketAdapters/P975/P975Inventory.h"
#include "MagicStar/PacketAdapters/P975/P975ItemRegistry.h"
#include "MagicStar/PacketAdapters/P975/P975LevelEvent.h"
#include "MagicStar/PacketAdapters/P975/P975PlayerPresentation.h"
#include "MagicStar/PacketAdapters/P1001/P1001InventoryTransaction.h"
#include "MagicStar/PacketAdapters/P1001/P1001ServerNotifications.h"
#include "MagicStar/PacketAdapters/P2168/P2168Actor.h"
#include "MagicStar/PacketAdapters/P2168/P2168Inventory.h"
#include "MagicStar/PacketAdapters/P2168/P2168InventoryEgress.h"
#include "MagicStar/PacketAdapters/P2168/P2168InventoryTransaction.h"
#include "MagicStar/PacketAdapters/P2168/P2168TransactionReply.h"
#include "MagicStar/PacketAdapters/P2168/P2168ItemRegistry.h"
#include "MagicStar/PacketAdapters/P2168/P2168LevelEvent.h"
#include "MagicStar/PacketAdapters/P2193/P2193Actor.h"
#include "MagicStar/PacketAdapters/P2193/P2193Gameplay.h"
#include "MagicStar/PacketAdapters/P2193/P2193Inventory.h"
#include "MagicStar/PacketAdapters/P2193/P2193ItemRegistry.h"
#include "MagicStar/PacketAdapters/P2193/P2193WorldEgress.h"
#include "MagicStar/PacketAdapters/P2225/P2225ActorData.h"
#include "MagicStar/PacketAdapters/P2225/P2225AddItemActor.h"
#include "MagicStar/PacketAdapters/P2259/P2259Routes.h"
#include "MagicStar/PacketAdapters/P2259/P2259BlockItems.h"
#include "MagicStar/PacketAdapters/P2259/P2259ActorBlocks.h"
#include "MagicStar/PacketAdapters/Preview/PreviewInventoryInput.h"
#include "fixtures/SeatedPlayer.h"
#include "fixtures/PlayerRoster.h"
#include "fixtures/P121World.h"

#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>

using namespace magicstar::packet_adapters;
using namespace magicstar::tests::fixtures;

using Actor = P2225ActorDataConversionStatus;
using Inventory = P2225InventoryConversionStatus;
using magicstar::native::Sha256Lowercase;

void save(int protocol, const std::string& type, std::string_view body) {
    std::ofstream file;
    file.exceptions(std::ios::badbit | std::ios::failbit);
    file.open(std::to_string(protocol) + "." + type, std::ios::binary);
    file << body;
    file.close();
}

std::string shieldItem(std::uint64_t blockingTick) {
    auto item = equipmentItem(358);
    item[8] = 18; // Ten bytes of ordinary item data plus the shield's Int64 tick.
    for (unsigned shift = 0; shift < 64; shift += 8)
        item.push_back(static_cast<char>(blockingTick >> shift));
    return item;
}

std::string damagedShield() {
    using namespace std::string_view_literals;
    detail::StartGameWriter extra;
    // Version 1 little-endian NBT. One key keeps the Go writer's map order deterministic.
    extra.bytes = "\xff\xff\1\x0a\0\0\3\6\0Damage"sv;
    extra.little32(335);
    extra.byte(0);
    for (std::string_view block : {"minecraft:stone", "minecraft:dirt"}) {
        extra.little32(1);
        extra.little16(static_cast<std::uint16_t>(block.size()));
        extra.bytes.append(block);
    }
    extra.little64(0x1000000001234ULL);
    detail::StartGameWriter item;
    item.bytes = equipmentItem(358).substr(0, 8);
    item.string(extra.bytes);
    return item.bytes;
}

void exportShieldInventory(int protocol, auto& transport) {
    const auto air = equipmentItem(0);
    const std::pair<std::string, std::string> samples[] = {
        {"shield", shieldItem(0)}, {"blocking", shieldItem(0x1234)}, {"damaged", damagedShield()}, {"broken", air}};
    for (const auto& [variant, shield] : samples) {
        const auto emit = [&](int id, const std::string& body, const std::string& name) {
            std::string target;
            const auto status = transport(id, body, target, id == 31 ? 42 : 0);
            if (status != decltype(status)::Converted)
                throw std::runtime_error(name + " conversion " + std::to_string(protocol));
            save(protocol, name, target);
            return target;
        };
        const auto slot = [&](const std::string& header, const std::string& name) {
            const auto target = emit(50, header + shield, name);
            if (!target.ends_with(std::string_view(shield).substr(8)) ||
                (protocol >= 975 && !target.starts_with(header)))
                throw std::runtime_error("unnamed " + name + " slot " + std::to_string(protocol));
            return target;
        };
        const auto main = slot(std::string("\0\6\0\0", 4), variant);
        const auto hotbarStorage = std::string("\0\6\0\1", 4) + air;
        if (slot(hotbarStorage, variant + "_hotbar_storage") !=
            (protocol < 975 ? main : hotbarStorage + main.substr(4)))
            throw std::runtime_error(variant + " hotbar storage " + std::to_string(protocol));
        const auto offhand = slot(std::string("\x77\0\0\0", 4), variant + "_offhand");
        const auto stored = std::string("\x77\0\0\1", 4) + air;
        // Before 975 both forms project to the same mandatory container fields.
        if (slot(stored, variant + "_storage") != (protocol < 975 ? offhand : stored + offhand.substr(4)))
            throw std::runtime_error(variant + " offhand storage " + std::to_string(protocol));
        emit(49, std::string("\x77\1", 2) + shield + std::string(10, '\0'), variant + "_content");
        const auto held = std::string("\x82\1", 2) + shield;
        emit(31, held + std::string("\6\6\0", 3), variant + "_main");
        emit(31, held + std::string("\0\0\x77", 3), variant + "_remote");
    }
}

std::string projectRoster(int protocol, const std::string& body) {
    using Status = PlayerListConversionStatus;
    if (protocol <= 1001) {
        std::vector<std::string> groups;
        const auto colour = protocol < 800 ? LegacyPlayerListColour::Absent : LegacyPlayerListColour::Present;
        const auto status = protocol == 1001 ? convertP2225PlayerListToP1001(body, groups)
                                             : ConvertP2225PlayerListToP975(body, groups, colour);
        if (status != Status::Converted || groups.size() != 1)
            throw std::runtime_error("single-action roster " + std::to_string(protocol));
        return std::move(groups.front());
    }
    if (protocol == 2168 || protocol == 2193) {
        std::string converted;
        if (ConvertP2225PlayerListToP2168(body, converted) != Status::Converted)
            throw std::runtime_error("player roster " + std::to_string(protocol));
        return converted;
    }
    static_assert(p2259::SharedServerPacket(63) && p2259::SharedServerPacket(14));
    return body;
}

void appendShieldStates(int protocol, detail::StartGameWriter& trace, auto& projectActor) {
    // Synthetic 2225 flag snapshots. The Go readers derive their own masks from the target enums.
    constexpr std::int64_t collision = 1LL << 48, sneaking = 1LL << 1;
    constexpr std::int64_t blocking = 1LL << (72 - 64), raising = 1LL << (73 - 64);
    constexpr std::int64_t blocked = 1LL << (74 - 64), damaged = 1LL << (75 - 64);
    const auto crouched = collision | sneaking;
    std::uint64_t tick = 0x100000000ULL;
    const auto update = [&](std::int64_t flags, std::int64_t flagsTwo) {
        detail::StartGameWriter body;
        body.varUInt64(130);
        body.varUInt32(2);
        const auto word = [&](std::uint32_t key, std::int64_t value) {
            body.varUInt32(key);
            body.varUInt32(7);
            body.byte(7); // The native type selector is absent through 1001.
            body.varSigned64(value);
        };
        word(0, flags);
        word(92, flagsTwo);
        body.varUInt32(0);
        body.varUInt32(0);
        body.varUInt64(++tick);
        std::string converted;
        if (!projectActor(39, body.bytes, converted))
            throw std::runtime_error("shield actor data " + std::to_string(protocol));
        trace.string('\x27' + converted);
    };
    update(crouched, 0);
    update(crouched, raising);
    update(crouched, blocking);
    update(crouched, blocking | blocked);
    update(crouched, blocking);
    update(crouched, blocking | damaged);
    update(crouched, 0);
    update(collision, 0);
}

std::string projectPlayer(int protocol, auto& projectActor, const RosterPlayer& player, std::uint64_t runtime,
                          std::string_view held) {
    detail::StartGameWriter actor;
    actor.bytes = player.uuid();
    actor.string(player.name);
    actor.varUInt64(runtime);
    actor.string("q");
    actor.bytes.append(36, '\0'); // Position, velocity and rotations.
    actor.bytes.append(held);
    actor.bytes.append(4, '\0'); // Game type, metadata and two property counts.
    actor.littleSigned64(player.unique);
    actor.bytes.append(5, '\0'); // Permissions, ability layers, links and absent passenger.
    actor.string("abc");
    actor.little32(8);
    std::string converted;
    if (!projectActor(12, actor.bytes, converted)) throw std::runtime_error("join " + std::to_string(protocol));
    detail::PacketCursor prefix(converted);
    if (prefix.readBytes(16) != player.uuid() || prefix.readString() != player.name || prefix.var64() != runtime)
        throw std::runtime_error("join identity " + std::to_string(protocol));
    return converted;
}

void exportPlayerLifecycle(int protocol, auto& projectActor) {
    // One length-prefixed sequence preserves order and multiplicity across packet types.
    detail::StartGameWriter trace;
    const auto add = [&](const RosterPlayer& player, std::uint64_t runtime, std::string_view held) {
        trace.string('\x0c' + projectPlayer(protocol, projectActor, player, runtime, held));
    };
    const auto visitorEntry = visitor.rosterAdd("false", 0x80112233);
    trace.string('\x3f' + projectRoster(protocol, '\2' + visitorEntry + resident.rosterAdd("false")));
    add(visitor, 128, equipmentItem(883));
    add(resident, 129, equipmentItem(0));
    detail::StartGameWriter remove;
    remove.varSigned64(visitor.unique); // RemoveActor identifies the actor by signed unique ID.
    trace.string('\x0e' + remove.bytes);
    trace.string('\x3f' + projectRoster(protocol, '\1' + visitor.rosterRemove()));
    trace.string('\x3f' + projectRoster(protocol, '\1' + visitorEntry));
    add(visitor, 130, shieldItem(0));
    appendShieldStates(protocol, trace, projectActor);
    save(protocol, "lifecycle", trace.bytes);
}

void exportIconCrack(int protocol, auto& projectLevelEvent) {
    const auto particle = [&](const std::string& name, std::int16_t item) {
        detail::StartGameWriter native;
        native.varSigned32(0x400e); // Mojang's legacy particle mask | IconCrack (14).
        native.float32(-12.5f);
        native.float32(64.25f);
        native.float32(3.75f);
        native.varSigned32(std::int32_t{item} * 65536);
        std::string target;
        if (!projectLevelEvent(native.bytes, target))
            throw std::runtime_error("IconCrack " + name + " " + std::to_string(protocol));
        save(protocol, "icon_crack_" + name, target);
    };
    particle("apple", 883);
    particle("shield", 358);
}

void exportDroppedItems(int protocol, auto& projectActor) {
    const auto drop = [&](const std::string& name, std::string_view item, std::int64_t unique,
                          std::uint64_t runtime, bool fromFishing) {
        detail::StartGameWriter native;
        native.varSigned64(unique);
        native.varUInt64(runtime);
        native.bytes.append(item);
        for (float component : {-12.5f, 64.25f, 3.75f, 0.125f, -0.5f, 0.25f}) native.float32(component);
        // Native AddItemActor carries a typed variant and no actor property lists.
        native.bytes.append("\1\2\2\2\x0a", 5);
        native.byte(fromFishing);
        std::string target;
        if (!projectActor(15, native.bytes, target))
            throw std::runtime_error("AddItemActor " + name + " " + std::to_string(protocol));
        save(protocol, "drop_" + name, target);
    };
    auto apples = equipmentItem(883);
    apples[2] = 2;
    drop("apple", apples, -0x100000001LL, 0x200000082ULL, true);
    drop("shield", shieldItem(0x1000000001234ULL), -0x100000002LL, 0x200000083ULL, false);
}

void exportSamples(int protocol, std::string_view registry, auto projectActor, auto equipment, auto projectLevelEvent) {
    save(protocol, "registry", registry);
    exportIconCrack(protocol, projectLevelEvent);
    exportDroppedItems(protocol, projectActor);
    exportPlayerLifecycle(protocol, projectActor);
    exportShieldInventory(protocol, equipment);
    const auto apple = equipmentItem(883);
    const auto blockItem = [](int id, std::uint32_t state) {
        auto item = equipmentItem(id);
        std::string block;
        wire::appendVarUInt32(block, state);
        item.replace(7, 1, block);
        return item;
    };
    // 1001 shares the item registry but cannot represent this block state.
    const auto other = protocol == 1001 ? blockItem(1, 0x002ddf5eU) : equipmentItem(791);
    const auto hand = [](const std::string& item) {
        return std::string("\x82\1", 2) + item + std::string("\3\3\0", 3);
    };
    const auto armor = [&](const std::string& item) {
        return std::string("\x82\1", 2) + item + apple + std::string(24, '\0');
    };
    std::string target;
    using Status = decltype(equipment(31, hand(apple), target, 42));
    for (const std::string kind : {"apple", "other", "disc_press", "restored"}) {
        if (kind == "disc_press" && protocol != 2259) continue;
        const auto item = kind == "disc_press" ? blockItem(-1251, 0x1afbb42cU) : kind == "other" ? other : apple;
        if (!projectActor(12, playerWithBlockSeat(blockSeat(1), item), target))
            throw std::runtime_error("player spawn " + std::to_string(protocol));
        save(protocol, kind + "_spawn", target);
        if (equipment(31, hand(item), target, 42) != Status::Converted)
            throw std::runtime_error("held item " + std::to_string(protocol));
        save(protocol, kind + "_hand", target);
        if (equipment(32, armor(item), target, 42) != Status::Converted)
            throw std::runtime_error("armor " + std::to_string(protocol));
        save(protocol, kind + "_armor", target);
    }
    if (protocol >= 2225) return;
    const auto unsupportedArmor = armor(other);
    target = "unchanged";
    const auto before = target;
    for (auto recipient : {130, 0}) {
        if (equipment(31, hand(other), target, recipient) != Status::Unsupported || target != before ||
            equipment(32, unsupportedArmor, target, recipient) != Status::Unsupported || target != before)
            throw std::runtime_error("authoritative equipment " + std::to_string(protocol));
    }
    if (equipment(32, unsupportedArmor + 'x', target, 42) != Status::Malformed || target != before ||
        equipment(32, unsupportedArmor.substr(0, unsupportedArmor.size() - 1), target, 42) != Status::Malformed || target != before ||
        equipment(31, hand(other) + 'x', target, 42) != Status::Malformed || target != before)
        throw std::runtime_error("malformed equipment " + std::to_string(protocol));
}

std::optional<ItemIdentity> selectionIdentity(std::int16_t id, std::uint32_t metadata) {
    if (metadata != 0) return std::nullopt;
    if (id == 883) return ItemIdentity{"minecraft:apple", 0};
    if (id == 358) return ItemIdentity{"minecraft:shield", 0};
    return std::nullopt;
}

std::string receiveFrame(std::string_view body, auto convert) {
    std::string output;
    const auto status = convert('\x1f' + std::string(body), output);
    if (status != decltype(status)::Converted || !output.starts_with('\x1f'))
        throw std::runtime_error("MobEquipment frame not converted");
    return output.substr(1);
}

void checkShieldTransactions(int protocol, auto send, auto receive) {
    // ClickAir with a negative Y, no face, slot 6 and a tick above uint32.
    const auto prefix = std::string("\2\0\2\2\4\7\6\xff\14", 9);
    const auto tail = shieldItem(0x1000000001234ULL) + std::string(25, '\0') + "\1\1";
    const auto check = [&](int request, char hand) {
        std::string source(1, static_cast<char>(-2 * request - (request != 0)));
        if (request == -2) source.append("\1\1\7\2\3\6", 6);
        else source.push_back('\0');
        const auto start = source.size();
        source += prefix + hand + tail;
        const auto omit = OmitLegacyOffhandShieldFeedback(protocol, 129, source,
            [](std::int16_t id, std::uint32_t aux) -> std::optional<ItemIdentity> {
                if (id != 358 || aux) return std::nullopt;
                return ItemIdentity{"minecraft:shield", 0};
            });
        if (omit != (protocol < 2193 && hand == 1 && request == 0))
            throw std::runtime_error("incorrect offhand feedback policy for " + std::to_string(protocol));
        std::string projected = "unchanged", normalized;
        const auto sent = send(source, projected);
        if (hand == 1 && protocol < 2193) {
            if (sent != decltype(sent)::Unsupported || projected != "unchanged")
                throw std::runtime_error("legacy shield use lost its hand " + std::to_string(protocol));
            return;
        }
        if (sent != decltype(sent)::Converted)
            throw std::runtime_error("outbound shield transaction rejected " + std::to_string(protocol) +
                                     "/" + std::to_string(request));
        const auto received = receive(projected, normalized);
        if (received != decltype(received)::Converted)
            throw std::runtime_error("inbound shield transaction rejected " + std::to_string(protocol) +
                                     "/" + std::to_string(request));
        if (protocol <= 686) source[start + 3] = source[source.size() - 2] = 0;
        if (protocol <= 924) source.back() = 0;
        if (normalized != source) throw std::runtime_error("shield transaction changed " + std::to_string(protocol));
        save(protocol, (hand == 0 ? "use_shield_" : "offhand_shield_") + std::to_string(request), projected);
    };
    for (int request : {0, -1, -2, -3}) {
        check(request, 0);
        check(request, 1);
    }
    const auto shield = shieldItem(0x1000000001234ULL);
    const auto interaction = [&](const std::string& name, const std::string& body) {
        std::string projected, normalized;
        const auto sent = send(body, projected);
        if (sent != decltype(sent)::Converted)
            throw std::runtime_error("shield " + name + " projection " + std::to_string(protocol));
        const auto read = receive(projected, normalized);
        if (read != decltype(read)::Converted || normalized != body)
            throw std::runtime_error("shield " + name + " round trip " + std::to_string(protocol));
        save(protocol, name + "_shield", projected);
    };
    interaction("attack", std::string("\0\0\3\0\x82\1\2\14\0", 9) + shield + std::string(24, '\0'));
    interaction("release", std::string("\0\0\4\0\2\14", 6) + shield + std::string(13, '\0'));
}

auto legacyLevelEvent(const auto* binding, auto projectBlock) {
    return [binding, projectBlock](std::string_view body, std::string& output) {
        return ConvertP2225LevelEventForLegacy(body, output, projectBlock,
            [binding](auto id) { return binding->TargetId(id); }) == P975LevelEventStatus::Converted;
    };
}

void visitLegacy(int protocol, std::string_view registry, auto& visit) {
    P944PreparedItemRegistry prepared;
    const auto layout = protocol == 944 ? Legacy924Or944::P944 : Legacy924Or944::P924;
    if (PrepareP944ItemRegistry(registry, magicstar::native::Sha256Lowercase, prepared, layout, protocol)
        != P944RegistryStatus::Converted) throw std::runtime_error("registry conversion");
    if (protocol < 776) {
        const auto* delta = detail::FindP121RegistryDelta(protocol);
        std::string embedded, start;
        P975StartGameSourceMetadata metadata;
        if (!delta || BuildP121EmbeddedItemRegistry(prepared.body, embedded, delta->componentBasedItems) !=
            ItemRegistryStatus::Converted || ConvertP2225VanillaStartGameToP121(
                magicstar::tests::world121::canonicalStartGame(), start, metadata, protocol, nullptr, embedded) !=
            StartGameConversionStatus::Converted) throw std::runtime_error("embedded item table");
        prepared.body.swap(start);
    }
    const auto* binding = prepared.binding.get();
    if (!binding->TargetId(883) || binding->TargetId(791)) throw std::runtime_error("fixture item mismatch");
    if (protocol > 712) {
        for (int slots : {27, 54}) {
            const auto prefix = "chest_" + std::to_string(slots);
            auto window = P944InventoryWindow::Open(std::string_view("\3\0\0\0\0\1", 6));
            const auto contents = std::string(1, 3) + static_cast<char>(slots) +
                std::string(8 * (slots - 1), '\0') + equipmentItem(883) + std::string("\7\0", 2) + equipmentItem(0);
            std::string target;
            if (ConvertP2225InventoryContentToP944(contents, target, binding, layout, protocol, &window) !=
                Inventory::Converted) throw std::runtime_error("chest snapshot " + std::to_string(protocol));
            save(protocol, prefix, target);
            const auto delta = std::string(1, 3) + static_cast<char>(slots - 1) + std::string(2, '\0');
            for (int item : {0, 883}) {
                if (ConvertP2225InventorySlotToP944(delta + equipmentItem(item), target, binding, layout, protocol,
                                                    window) != Inventory::Converted)
                    throw std::runtime_error("chest update " + std::to_string(protocol));
                save(protocol, prefix + (item ? "_restore" : "_clear"), target);
            }
            target = "unchanged";
            auto stored = delta;
            stored.back() = 1;
            if (ConvertP2225InventorySlotToP944(stored + equipmentItem(883) + equipmentItem(0), target, binding,
                                                layout, protocol, window) != Inventory::Unsupported || target != "unchanged")
                throw std::runtime_error("unexpected chest storage " + std::to_string(protocol));
        }
        // A valid binding must not turn a real storage item into the empty
        // player slot fallback, even when the replacement is air.
        for (const auto& header : {std::string("\x77\0\0\1", 4), std::string("\0\6\0\1", 4)}) {
            const auto storedApple = header + equipmentItem(883) + equipmentItem(0);
            std::string target = "unchanged";
            if (ConvertP2225InventorySlotToP944(storedApple, target, binding, layout, protocol) !=
                Inventory::Unsupported || target != "unchanged")
                throw std::runtime_error("fixed player slot accepted bound storage " + std::to_string(protocol));
        }
    }
    const P975ItemResolvers items{{}, [&](std::int16_t id, std::uint32_t meta) -> std::optional<P975NativeItem> {
        const auto* fact = binding->FindIncoming(id);
        if (!fact) return std::nullopt;
        const auto expected = selectionIdentity(fact->source_id, meta);
        if (!expected || expected->identifier != fact->name) return std::nullopt;
        return P975NativeItem{fact->source_id, 0};
    }};
    checkShieldTransactions(protocol,
        [&](auto body, auto& output) {
            return ConvertP2225InventoryTransactionToP944(body, output, binding, layout, protocol);
        },
        [&](auto body, auto& output) {
            const P975TransactionResolvers resolved{items, {}};
            if (protocol == 944) return ConvertP944TransactionBodyToP2225(body, output, resolved);
            if (protocol == 924)
                return ConvertP944TransactionBodyToP2225<Legacy924Or944::P924>(body, output, resolved);
            return ConvertP121TransactionBodyToP2225(protocol, body, output, resolved,
                                                      SelectLegacyBlockProjector(protocol));
        });
    visit(protocol, prepared.body,
        [&](int id, std::string_view body, auto& output) {
            return ConvertP2225ActorToP944(id, body, output, binding, protocol) == Actor::Converted;
        },
        [&](int id, std::string_view body, auto& output, auto recipient) {
            if (id == 49) return ConvertP2225InventoryContentToP944(body, output, binding, layout, protocol);
            if (id == 50) return ConvertP2225InventorySlotToP944(body, output, binding, layout, protocol);
            return ConvertP2225EquipmentToP944(id, body, output, binding, protocol, recipient);
        },
        legacyLevelEvent(binding, SelectLegacyBlockProjector(protocol)),
        [&](std::string_view body) {
            std::string output;
            if (ConvertP944EquipmentBodyToP2225(body, output, items) != Inventory::Converted)
                throw std::runtime_error("legacy equipment input " + std::to_string(protocol));
            return output;
        });
}

void visitProtocols(std::string_view registry, auto visit) {
    for (int protocol : kP121SupportedProtocols) visitLegacy(protocol, registry, visit);
    for (int protocol : {924, 944}) visitLegacy(protocol, registry, visit);
    P975PreparedItemRegistry p975;
    if (PrepareP975ItemRegistry(registry, Sha256Lowercase, p975) != P975ItemRegistryStatus::Converted)
        throw std::runtime_error("975 registry");
    const P975ItemResolvers resolve{
        [&](std::int16_t id, std::uint32_t) { return p975.binding->TargetId(id); },
        [&](std::int16_t id, std::uint32_t meta) -> std::optional<P975NativeItem> {
            const auto source = p975.binding->SourceId(id);
            if (!source || !selectionIdentity(*source, meta)) return std::nullopt;
            return P975NativeItem{*source, 0};
        }};
    checkShieldTransactions(975,
        [&](auto body, auto& output) { return ConvertP2225InventoryTransactionBodyToP975(body, output, resolve); },
        [&](auto body, auto& output) { return ConvertP975InventoryTransactionBodyToP2225(body, output, {resolve, {}}); });
    visit(975, p975.body,
        [&](int id, std::string_view body, auto& output) {
            if (id == 15) return ConvertP2225AddItemActorToP975(body, output, resolve) == Actor::Converted;
            if (id == 39) return ConvertP2225ActorDataToP975(body, output) == Actor::Converted;
            return ConvertP2225AddPlayerToP975(body, output, resolve) == Actor::Converted;
        },
        [&](int id, std::string_view body, auto& output, auto recipient) {
            if (id == 49) return ConvertP2225InventoryToP975(P975InventoryPacket::Content, body, output, resolve);
            if (id == 50) return ConvertP2225InventoryToP975(P975InventoryPacket::Slot, body, output, resolve);
            const auto type = id == 31 ? P975InventoryPacket::MobEquipment : P975InventoryPacket::ArmourEquipment;
            return ConvertP2225InventoryToP975(type, body, output, resolve, recipient);
        },
        legacyLevelEvent(p975.binding.get(), ProjectP2225BlockNetworkIdToP975),
        [&](std::string_view body) {
            return receiveFrame(body, [&](auto frame, auto& output) {
                return ConvertP975MobEquipmentFrameToP2225(frame, output, resolve);
            });
        });
    using Notice = P1001NotificationStatus;
    checkShieldTransactions(1001,
        [](auto body, auto& output) { return convertP2225InventoryTransactionToP1001(body, output); },
        [](auto body, auto& output) {
            return convertP1001InventoryTransactionBodyToP2225(body, output, {selectionIdentity, {}});
        });
    visit(1001, registry,
        [](int id, std::string_view body, auto& output) {
            if (id == 15) return convertP2225AddItemActorToP1001(body, output) == Actor::Converted;
            if (id == 39) return convertP2225ActorDataToP1001(body, output) == Actor::Converted;
            return PrepareP1001Notification(id, body, output) == Notice::Converted;
        },
        [](int id, std::string_view body, auto& output, auto recipient) {
            if (id == 49) return convertP2225InventoryContentToP1001(body, output);
            if (id == 50) return convertP2225InventorySlotToP1001(body, output);
            if (id == 31) return convertP2225MobEquipmentToP1001(body, output, recipient);
            const auto status = PrepareP1001Notification(id, body, output, nullptr, nullptr, recipient);
            if (status == Notice::Converted) return Inventory::Converted;
            if (status == Notice::Omitted) return Inventory::Unsupported;
            if (status == Notice::Rejected) return Inventory::Malformed;
            throw std::runtime_error("unexpected 1001 armor route");
        },
        [](std::string_view body, auto& output) {
            return PrepareP1001Notification(25, body, output, [](std::int16_t id) -> std::optional<std::int16_t> {
                return selectionIdentity(id, 0) ? std::optional{id} : std::nullopt;
            }) == Notice::Converted;
        },
        [](std::string_view body) {
            return receiveFrame(body, [](auto frame, auto& output) {
                return convertP1001MobEquipmentFrameToP2225(frame, output, {selectionIdentity, {}});
            });
        });
    P2168PreparedItemRegistry p2168;
    if (PrepareP2168ItemRegistry(registry, Sha256Lowercase, p2168) != P2168ItemRegistryStatus::Converted)
        throw std::runtime_error("2168 registry");
    checkShieldTransactions(2168,
        [&](auto body, auto& output) { return P2225InventoryTransactionToP2168(body, output, *p2168.binding); },
        [&](auto body, auto& output) {
            return ConvertP2168InventoryTransactionBodyToP2225(body, output,
                {{p2168.binding.get(), selectionIdentity}, {}});
        });
    visit(2168, p2168.body,
        [&](int id, std::string_view body, auto& output) {
            if (id == 15) return ConvertP2225AddItemActorToP2168(body, output, *p2168.binding) == Actor::Converted;
            if (id == 39) return ConvertP2225ActorDataToP2168(body, output) == Actor::Converted;
            return ConvertP2225AddPlayerToP2168(body, output, *p2168.binding) == Actor::Converted;
        },
        [&](int id, std::string_view body, auto& output, auto recipient) {
            if (id == 49 || id == 50) return ConvertP2168BoundInventory(id, body, output, *p2168.binding);
            return id == 31 ? P2225MobEquipmentToP2168(body, output, *p2168.binding, recipient)
                            : P2225MobArmourEquipmentToP2168(body, output, *p2168.binding, recipient);
        },
        [&](std::string_view body, auto& output) {
            return ConvertP2225LevelEventToP2168(body, output, p2168.binding.get()) == LegacyLevelEventStatus::kValidated;
        },
        [&](std::string_view body) {
            return receiveFrame(body, [&](auto frame, auto& output) {
                return P2168MobEquipmentFrameToP2225(frame, output, {p2168.binding.get(), selectionIdentity, nullptr});
            });
        });
    P2193PreparedItemRegistry p2193;
    if (PrepareP2193ItemRegistry(registry, Sha256Lowercase, p2193) != ItemRegistryStatus::Converted)
        throw std::runtime_error("2193 registry");
    checkShieldTransactions(2193,
        [&](auto body, auto& output) { return ConvertP2225InventoryTransactionToP2193(body, output, *p2193.binding); },
        [&](auto body, auto& output) {
            return ConvertP2193TransactionToP2225(body, output, {*p2193.binding, selectionIdentity, {}});
        });
    visit(2193, p2193.body,
        [&](int id, std::string_view body, auto& output) {
            if (id == 15) return ConvertP2225AddItemActorToP2193(body, output, *p2193.binding) == Actor::Converted;
            if (id == 39) return ConvertP2225ActorDataToP2193(body, output) == Actor::Converted;
            return ConvertP2225AddPlayerToP2193(body, output, *p2193.binding) == Actor::Converted;
        },
        [&](int id, std::string_view body, auto& output, auto recipient) {
            return ConvertP2225ItemTransportBodyToP2193(id, body, output, *p2193.binding, recipient);
        },
        [&](const std::string& body, auto& output) {
            auto event = PrepareP2193WorldPayload(DescribeP2193WorldPacket(25), body, {42, p2193.binding.get()});
            if (event.disposition != P2193WorldSendDisposition::Forward) return false;
            output = std::move(event.bytes);
            return true;
        },
        [&](std::string_view body) {
            std::string output;
            if (ConvertP2193EquipmentBodyToP2225(body, output, (2193ULL << 16) | 130, *p2193.binding, selectionIdentity)
                != P2193InventoryStatus::Converted) throw std::runtime_error("2193 equipment input");
            return output;
        });
    static_assert(!p2259::SharedServerPacket(31) && !p2259::SharedServerPacket(32) && p2259::SharedServerPacket(162));
    const auto shared = [](int, std::string_view body, auto& output, auto) {
        output.assign(body);
        return Inventory::Converted;
    };
    const auto original = [](std::string_view body) { return std::string(body); };
    using Model = preview_wire::WireModel;
    const auto transaction = [](Model from, Model to) {
        return [from, to](std::string_view body, std::string& output) {
            preview_ingress::InventoryInputLayout layout;
            return preview_ingress::ProjectInventoryInput(body, preview_ingress::InventoryPacket::Transaction,
                                                          from, to, output, layout)
                ? Inventory::Converted : Inventory::Unsupported;
        };
    };
    const auto nativeTransaction = transaction(Model::P2225, Model::P2225);
    checkShieldTransactions(2225, nativeTransaction, nativeTransaction);
    checkShieldTransactions(2259, transaction(Model::P2225, Model::P2259), transaction(Model::P2259, Model::P2225));
    visit(2225, registry,
        [](int, std::string_view body, auto& output) { output.assign(body); return true; }, shared,
        [](std::string_view body, auto& output) { output.assign(body); return true; }, original);
    visit(2259, registry,
        [](int id, std::string_view body, auto& output) {
            return p2259::ProjectActorBlocks(id, body, output);
        },
        [](int id, std::string_view body, auto& output, auto recipient) {
            return p2259::ProjectBlockItems(id, body, output, recipient) ? Inventory::Converted : Inventory::Unsupported;
        },
        [](std::string_view body, auto& output) { return p2259::ProjectBlockItems(25, body, output); },
        [](std::string_view body) {
            std::string output;
            if (!p2259::ProjectHeldSelection(body, (2259ULL << 16) | 130, output))
                throw std::runtime_error("2259 equipment input");
            return output;
        });
}

struct ReturningHand {
    std::string spawn;
    std::string equipment;
    std::string pickupTrace;
};

ReturningHand selection(int sender, int observer, int step) {
    const auto path = std::to_string(sender) + "." + std::to_string(observer) + "." + std::to_string(step) + ".select";
    std::ifstream input(path, std::ios::binary);
    char bytes[512];
    input.read(bytes, sizeof bytes);
    if (!input.eof() || input.bad() || !input.gcount()) throw std::runtime_error("invalid selection " + path);
    detail::P2225InventoryCursor trace({bytes, static_cast<std::size_t>(input.gcount())});
    const auto spawn = trace.slice();
    const auto hand = trace.slice();
    const auto pickup = step == 0 ? trace.take(trace.remaining()) : std::string_view{};
    if (!trace.finished() || spawn.size() < 2 || spawn.front() != 12 || hand.size() < 2 || hand.front() != 31 ||
        (step == 0 && pickup.empty()))
        throw std::runtime_error("invalid selection frames " + path);
    return {std::string(spawn.substr(1)), std::string(hand.substr(1)), std::string(pickup)};
}

struct NativeHand {
    std::uint64_t runtime;
    std::string_view item;
};

NativeHand readHand(int sender, std::string_view canonical) {
    std::size_t offset = 0;
    const auto runtime = wire::readVarUInt<std::uint64_t>(canonical, offset);
    if (!runtime || *runtime != ((static_cast<std::uint64_t>(sender) << 16) | 130))
        throw std::runtime_error("unexpected returning runtime " + std::to_string(sender));
    detail::P2225InventoryCursor cursor(canonical.substr(offset));
    P2225ItemInstanceNewView item;
    if (!ReadP2225ItemInstanceNew(cursor, item) || cursor.take(3).size() != 3 || !cursor.finished())
        throw std::runtime_error("invalid canonical hand " + std::to_string(sender));
    return {*runtime, item.raw_bytes};
}

std::string pickupTrace(int sender, int observer, std::string_view apple, auto& projectActor) {
    // Reuse the translated item, including its count and stack ID, for the entire transfer.
    const auto unique = -0x100000001LL - sender;
    const auto runtime = 0x200000082ULL + sender;
    detail::StartGameWriter drop, pickup, removal;
    drop.varSigned64(unique);
    drop.varUInt64(runtime);
    drop.bytes.append(apple);
    for (float component : {-12.5f, 64.25f, 3.75f, 0.125f, -0.5f, 0.25f}) drop.float32(component);
    drop.varUInt32(0); // No metadata.
    drop.boolean(false);
    pickup.varUInt64(runtime);
    pickup.varUInt64(129); // Resident, distinct from the returning visitor and the item.
    removal.varSigned64(unique);
    const auto shared = [&](std::uint32_t id, std::string_view body) {
        if (observer <= 975)
            return id == 14 ? ValidateP975NativeBootstrapBody(id, body) : ValidateP975NativeGameplayBody(id, body);
        switch (observer) {
        case 1001: return ClassifyP1001Notification(id) == P1001NotificationRoute::Unrouted;
        case 2168: return IsP2168NativeBootstrapPacket(id);
        case 2193: return DescribeP2193WorldPacket(id).payload == P2193WorldPayload::NativeBody;
        case 2225: return true;
        case 2259: return p2259::SharedServerPacket(id);
        default: return false;
        }
    };
    std::string projected;
    if (!projectActor(15, drop.bytes, projected) || !shared(17, pickup.bytes) || !shared(14, removal.bytes))
        throw std::runtime_error("unsupported item lifetime to " + std::to_string(observer));
    detail::StartGameWriter trace;
    trace.string('\x0f' + projected);
    trace.string('\x11' + pickup.bytes);
    trace.string('\x0e' + removal.bytes);
    return std::move(trace.bytes);
}

void checkPairs(std::string_view registry) {
    constexpr int steps = 6;
    std::map<int, std::array<std::string, steps>> choices;
    visitProtocols(registry, [&](int sender, auto const&, auto, auto, auto, auto receive) {
        for (int step = 0; step < steps; ++step) {
            auto& canonical = choices[sender][step];
            canonical = receive(selection(sender, sender, step).equipment);
            if (canonical != selection(sender, 2225, step).equipment)
                throw std::runtime_error("canonical mismatch " + std::to_string(sender) + "/" + std::to_string(step));
        }
    });
    std::size_t pairs = 0;
    visitProtocols(registry, [&](int observer, auto const&, auto projectActor, auto equipment, auto, auto) {
        for (const auto& [sender, updates] : choices) {
            std::string target;
            for (int step = 0; step < steps; ++step) {
                const auto expected = selection(sender, observer, step);
                const auto hand = readHand(sender, updates[step]);
                if (projectPlayer(observer, projectActor, visitor, hand.runtime, hand.item) != expected.spawn)
                    throw std::runtime_error("rejoin hand mismatch " + std::to_string(sender) + " to " +
                                             std::to_string(observer) + "/" + std::to_string(step));
                const auto status = equipment(31, updates[step], target, 42);
                if (status != decltype(status)::Converted || target != expected.equipment)
                    throw std::runtime_error("delivery mismatch " + std::to_string(sender) + " to " +
                                             std::to_string(observer) + "/" + std::to_string(step));
                if (step == 0 && pickupTrace(sender, observer, hand.item, projectActor) != expected.pickupTrace)
                    throw std::runtime_error("item lifetime mismatch " + std::to_string(sender) + " to " +
                                             std::to_string(observer));
            }
            ++pairs;
        }
    });
    if (choices.size() != 24 || pairs != 24 * 24) throw std::runtime_error("incomplete equipment matrix");
    std::cout << pairs << " ordered equipment pairs, " << steps * pairs << " updates OK\n";
    std::cout << steps * pairs << " returning player hands matched their first equipment update\n";
    std::cout << pairs << " linked item drop, pickup and removal sequences OK\n";
}

int main(int argc, char** argv) {
    if (argc != 2 && !(argc == 3 && std::string_view(argv[2]) == "--pairs")) return 1;
    std::ifstream file(argv[1], std::ios::binary);
    std::string registry(113566, '\0');
    if (!file.read(registry.data(), registry.size()) || file.peek() != EOF || file.bad() ||
        magicstar::native::Sha256Lowercase(registry) != detail::kP944NativeItemRegistrySha256) return 2;
    try {
        if (argc == 3) checkPairs(registry);
        else visitProtocols(registry, [](int protocol, std::string_view items, auto actor, auto equipment, auto event, auto) {
            exportSamples(protocol, items, actor, equipment, event);
        });
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 3;
    }
}
