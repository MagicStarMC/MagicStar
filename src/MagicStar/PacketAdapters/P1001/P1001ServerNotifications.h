#pragma once

#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/PacketAdapters/Common/ItemUseEvents.h"
#include "MagicStar/PacketAdapters/Common/LegacyMobEffect.h"
#include "MagicStar/PacketAdapters/Common/LegacyOptionalPackets.h"
#include "MagicStar/PacketAdapters/P2168/P2168BlockActorData.h"
#include "MagicStar/PacketAdapters/P2168/P2168BossEvent.h"
#include "MagicStar/PacketAdapters/P2168/P2168NativeBootstrap.h"
#include "MagicStar/PacketAdapters/P2168/P2168OptionalBootstrap.h"
#include "MagicStar/PacketAdapters/P2168/P2168Sound.h"
#include "MagicStar/PacketAdapters/P975/P975AvailableCommands.h"
#include "MagicStar/PacketAdapters/P975/P975Gameplay.h"
#include "MagicStar/PacketAdapters/P2225/P2225Actor.h"
#include "MagicStar/PacketAdapters/P2225/P2225ActorData.h"
#include "MagicStar/PacketAdapters/P2225/P2225DimensionDataReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225LegacyLevelEvent.h"
#include "MagicStar/PacketAdapters/P2225/P2225LocatorBar.h"
#include "MagicStar/PacketAdapters/P2225/P2225Roster.h"
#include "MagicStar/PacketAdapters/P2225/P2225TransferReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225UpdateEquipReader.h"
#include "MagicStar/PacketAdapters/Common/ResourcePackReader.h"
#include "MagicStar/PacketAdapters/P2193/P2193GearContent.h"
#include <bit>

#include <limits>

namespace magicstar::packet_adapters {

enum class P1001NotificationRoute { Unrouted, Bootstrap, Play, Omit };
enum class P1001NotificationStatus { Converted, Preserved, Omitted, Rejected };

[[nodiscard]] constexpr P1001NotificationRoute ClassifyP1001Notification(std::uint32_t id) {
    using Route = P1001NotificationRoute;
    if (IsLegacySourceOnlyNotification(id)) return Route::Omit;
    switch (id) {
    case 82: case 83: case 180: case 338: case 341:
        return Route::Bootstrap;
    case 12: case 25: case 27: case 28: case 32: case 46: case 47: case 56: case 74:
    case 38: case 80: case 130: case 138: case 164: case 300: case 325: case 326:
    case 81: case 85: case 93: case 123: case 124: case 142: case 177: case 190:
        return Route::Play;
    case 76:
        return Route::Bootstrap;
    case 16: case 324: case 351:
        return Route::Omit;
    default:
        return Route::Unrouted;
    }
}

namespace detail {

[[nodiscard]] inline P1001NotificationStatus ProjectP1001AddPlayer(
    std::string_view body, std::string& output) {
    using Status = P1001NotificationStatus;
    if (body.size() > kP2225ActorDataBodyBudget) return Status::Rejected;
    StartGameCursor cursor(body);
    cursor.skip(16);
    cursor.string();
    const auto actor = cursor.var64();
    cursor.string();
    for (unsigned scalar = 0; scalar < 9; ++scalar) cursor.finiteFloat();
    P2225ActorEnvelope view;
    if (actor == 0 || !ReadP2225ActorItem(body, cursor, view)) return Status::Rejected;
    const auto game_type = cursor.signed32();
    const auto metadata = cursor.offset();
    auto projection = projectP2225ActorPropertiesToP1001(body, cursor);
    if (!projection.complete) return Status::Rejected;
    const auto abilities = cursor.offset();
    ReadP2225AbilityData(cursor);
    ReadP2225ActorLinks(cursor);
    const auto passenger_start = cursor.offset();
    // 1001 has no block seat field. Preserve the player at the supplied world position.
    ReadP2225PassengerOfBlock(cursor);
    const auto passenger_end = cursor.offset();
    cursor.string();
    cursor.skip(4);
    if (!cursor.finished()) return Status::Rejected;
    const auto& item = view.item;
    const auto block = item.block_network_id == 0 ? std::optional<std::uint32_t>{0}
        : projectP2225BlockNetworkIdToP1001(item.block_network_id);
    if (projection.status != P2225ActorDataConversionStatus::Converted || (!block && item.item_id == 0) ||
        game_type < 0 || game_type > 6 || (item.item_id != 0 && item.user_data.empty()))
        return Status::Omitted;

    P2225InventoryWriter writer;
    writer.append(body.substr(0, view.item_offset));
    const auto zigzag = [](std::uint32_t bits) { return (bits << 1) ^ (0U - (bits >> 31)); };
    writer.var32(block ? zigzag(static_cast<std::uint32_t>(item.item_id)) : 0);
    if (item.item_id != 0 && block) {
        writer.append(item.count_bytes);
        writer.append(item.metadata_bytes);
        if (item.has_stack_network_id) writer.one();
        else writer.zero();
        writer.append(item.stack_network_id_bytes);
        writer.var32(zigzag(*block));
        writer.append(item.user_data_bytes);
    }
    writer.append(body.substr(view.item_end, metadata - view.item_end));
    writer.append(projection.bytes);
    writer.append(body.substr(abilities, passenger_start - abilities));
    writer.append(body.substr(passenger_end));
    return writer.finish(output) == P2225InventoryConversionStatus::Converted ? Status::Converted : Status::Rejected;
}

[[nodiscard]] inline P1001NotificationStatus ProjectP1001Armor(
    std::string_view body, std::string& output, std::uint64_t recipient) {
    using Status = P1001NotificationStatus;
    using Inventory = P2225InventoryConversionStatus;
    if (body.size() > kP2225InventoryBodyBudget) return Status::Rejected;
    P2225InventoryWriter writer;
    const auto use = IsRemoteEquipment(body, recipient) ? P1001ItemUse::RemoteEquipment : P1001ItemUse::Authoritative;
    const auto read = VisitP2225Equipment(body, P2225EquipmentLayout::Armor,
        [&](std::string_view bytes) { writer.append(bytes); return Inventory::Converted; },
        [&](const P2225ItemInstanceNewView& item) {
            WriteP1001InventoryItem(item, writer, use);
            return Inventory::Converted;
        });
    if (read != Inventory::Converted) return Status::Rejected;
    const auto status = writer.finish(output);
    if (status == Inventory::Unsupported) return Status::Omitted;
    return status == Inventory::Converted ? Status::Converted : Status::Rejected;
}

[[nodiscard]] inline P1001NotificationStatus ProjectP1001DimensionData(
    std::string_view body, std::string& output) {
    using Status = P1001NotificationStatus;
    if (body.size() > kP2225DimensionDataBodyBudget) return Status::Rejected;
    PacketCursor cursor(body);
    const auto count = cursor.var32();
    if (!cursor.valid() || count > 256 || cursor.count(count, kP2225DimensionDefinitionMinBytes) != count)
        return Status::Rejected;
    std::string target(body.substr(0, cursor.offset()));
    bool representable = true;
    const auto appendSigned = [&](std::int32_t value) {
        const auto bits = std::bit_cast<std::uint32_t>(value);
        wire::appendVarUInt32(target, (bits << 1) ^ (0U - (bits >> 31)));
    };
    for (std::uint32_t index = 0; index < count; ++index) {
        const auto definition = ReadP2225DimensionDefinition(cursor, body);
        if (!definition) return Status::Rejected;
        const auto maximum = static_cast<std::int64_t>(definition->minimum_y) + definition->height_range;
        const auto fields = definition->generator_dimension_and_pack;
        if (definition->height_range <= 0 || maximum > std::numeric_limits<std::int32_t>::max() ||
            !definition->default_biome.empty() || definition->cloud_height != 0 || definition->render_clouds ||
            fields.find_first_not_of('\0', fields.size() - 16) != std::string_view::npos) {
            representable = false;
            continue;
        }
        target.append(definition->name_field);
        appendSigned(static_cast<std::int32_t>(maximum));
        appendSigned(definition->minimum_y);
        target.append(fields.substr(0, fields.size() - 16));
    }
    if (!cursor.finished()) return Status::Rejected;
    if (!representable) return Status::Omitted;
    output.swap(target);
    return Status::Converted;
}

[[nodiscard]] inline P1001NotificationStatus ProjectP1001Skin(
    std::string_view body, std::string& output) {
    using Status = P1001NotificationStatus;
    if (body.size() > kP2225PlayerListBudget) return Status::Rejected;
    P2225RosterCursor cursor(body);
    P2225RosterBudget budget{body.size()};
    P2225RosterWriter writer(budget);
    bool trusted = false;
    bool unsupported = false;
    writer.append(cursor.take(16));
    if (!copyP2225RosterSkin(cursor, writer, {}, trusted, unsupported)) return Status::Rejected;
    writer.text(cursor.slice());
    writer.text(cursor.slice());
    writer.byte(trusted);
    if (!cursor.finished() || budget.exceeded) return Status::Rejected;
    if (unsupported) return Status::Omitted;
    auto target = writer.release();
    output.swap(target);
    return Status::Converted;
}

} // namespace detail

[[nodiscard]] inline P1001NotificationStatus PrepareP1001Notification(
    std::uint32_t id, std::string_view body, std::string& output,
    std::optional<std::int16_t> (*resolveItem)(std::int16_t) = nullptr,
    bool (*hasItem)(std::string_view) = nullptr, std::uint64_t recipient = 0) {
    using Status = P1001NotificationStatus;
    const auto preserve = [](bool valid) { return valid ? Status::Preserved : Status::Rejected; };
    switch (id) {
    case 12:
        return detail::ProjectP1001AddPlayer(body, output);
    case 25: {
        using Event = LegacyLevelEventStatus;
        const auto status = detail::ConvertP2225LevelEventBody(body, output, projectP2225BlockNetworkIdToP1001,
            [&](auto item) { return resolveItem ? resolveItem(item) : std::nullopt; });
        if (status == Event::kUnsupported || status == Event::kOmitted) return Status::Omitted;
        return status == Event::kValidated ? Status::Converted : Status::Rejected;
    }
    case 27: {
        const auto event = detail::ReadActorEvent(body);
        if (!event) return Status::Rejected;
        if (event->event == detail::kFeedActorEvent) {
            return detail::ProjectPackedItemData(event->data, [&](auto item) {
                return resolveItem ? resolveItem(item) : std::nullopt;
            }) ? Status::Preserved : Status::Omitted;
        }
        constexpr std::uint8_t updateStackSize = 69;
        return (event->event == updateStackSize && event->data >= 0 && event->data <= 255) ||
                 IsP2168ActorEvent(event->event, event->data)
            ? Status::Preserved : Status::Omitted;
    }
    case 28: case 130:
        return ValidateLegacyEffectNotification(1001, id, body) ? Status::Preserved : Status::Omitted;
    case 138:
        return ValidateP975NativeGameplayBody(id, body) ? Status::Preserved : Status::Omitted;
    case 32:
        return detail::ProjectP1001Armor(body, output, recipient);
    case 38: {
        detail::PacketCursor cursor(body);
        cursor.vars(2);
        const auto prefix = cursor.offset();
        const auto slots = cursor.var64();
        if (!cursor.finished() || slots > (UINT64_MAX >> 1)) return Status::Rejected;
        std::string target(body.substr(0, prefix));
        binary::appendVarUInt(target, slots << 1);
        output.swap(target);
        return Status::Converted;
    }
    case 46: case 47: {
        detail::PacketCursor cursor(body);
        cursor.byte();
        const auto type = static_cast<std::int8_t>(cursor.byte());
        if (id == 46) {
            cursor.vars(3);
            cursor.var64();
        } else {
            cursor.boolean();
        }
        if (!cursor.finished()) return Status::Rejected;
        return IsP2168ContainerType(type) ? Status::Preserved : Status::Omitted;
    }
    case 56:
        return preserve(ValidateP2168BlockActorData(body));
    case 74: {
        if (body.size() > 1024) return Status::Rejected;
        constexpr auto statusConverted = P2168BossEventStatus::kConverted;
        const auto status = ConvertP2225BossEventToP2168(body, output);
        return status == statusConverted ? Status::Converted
            : status == P2168BossEventStatus::kOmittedRequest ? Status::Omitted : Status::Rejected;
    }
    case 76:
        return ConvertP2225AvailableCommandsToP975(body, output) == P975AvailableCommandsConversionStatus::Converted
            ? Status::Converted : Status::Rejected;
    case 80: {
        struct AdvertisedItems {
            bool (*lookup)(std::string_view);
            bool ContainsName(std::string_view name) const { return lookup && lookup(name); }
        };
        return ValidateLegacyUpdateTrade(body, AdvertisedItems{hasItem}, projectP2225BlockNetworkIdToP1001)
            ? Status::Preserved : Status::Omitted;
    }
    case 81:
        return detail::ReadP2225MountEquipLayout(body) != detail::P2225MountEquipLayout::Invalid
            ? Status::Preserved : Status::Omitted;
    case 82:
        return preserve(body.size() <= kResourcePackBodyBudget && ReadResourcePackDataInfo(body));
    case 83:
        return preserve(body.size() <= kResourcePackChunkBodyBudget && ReadResourcePackChunkData(body));
    case 85: {
        if (body.size() > 65536) return Status::Rejected;
        detail::P2225InventoryCursor cursor(body);
        const auto gathering = detail::ReadP2225TransferFields(cursor);
        if (!gathering || !cursor.finished()) return Status::Rejected;
        if (*gathering) return Status::Omitted;
        std::string(body.substr(0, body.size() - 1)).swap(output);
        return Status::Converted;
    }
    case 93:
        return detail::ProjectP1001Skin(body, output);
    case 123: {
        detail::P2225LevelSoundEventView view;
        if (detail::ReadP2225LevelSoundEvent(body, view) != SoundConversionStatus::Converted)
            return Status::Rejected;
        if (view.sound_name == "undefined" || view.sound_name == "mount" ||
            view.sound_name == "dismount" || view.sound_name == "straw_bed.break_leave" ||
            !detail::IsP2168CommonSoundName(view.sound_name)) return Status::Omitted;
        if (detail::CanPreserveLegacyLevelSoundExtra(view)) return Status::Preserved;
        return detail::IsBlockSound(view.sound_name) &&
               detail::ProjectLevelSoundBlockId(body, view, output, projectP2225BlockNetworkIdToP1001)
            ? Status::Converted : Status::Omitted;
    }
    case 124: {
        const auto status = InspectP2225LegacyLevelEventGeneric(body);
        return status == LegacyLevelEventStatus::kValidated ? Status::Preserved
            : status == LegacyLevelEventStatus::kUnsupported ? Status::Omitted : Status::Rejected;
    }
    case 142:
        if (body.size() != 6) return Status::Rejected;
        return ProjectCompletedItemUse(body, output, [&](auto item) {
            return resolveItem ? resolveItem(item) : std::nullopt;
        }) ? Status::Converted : Status::Omitted;
    case 177: {
        if (body.size() > 1024 * 1024) return Status::Rejected;
        detail::PacketCursor cursor(body);
        const auto channel = cursor.readString();
        cursor.string();
        return preserve(cursor.finished() && !channel.empty() && channel.size() <= 256);
    }
    case 180:
        return detail::ProjectP1001DimensionData(body, output);
    case 164: {
        detail::PacketCursor cursor(body);
        const auto type = cursor.readString();
        std::string target(body.substr(0, cursor.offset()));
        const auto present = cursor.boolean();
        if (type == "adddebugmarkercube" && present) {
            const auto begin = cursor.offset();
            if (cursor.readString().size() > 4096) return Status::Rejected;
            for (int i = 0; i < 3; ++i) cursor.finiteFloat();
            if (!cursor.valid()) return Status::Rejected;
            target.append(body.substr(begin, cursor.offset() - begin));
            const auto colour = cursor.little32();
            for (unsigned shift : {16U, 8U, 0U, 24U}) {
                const auto bits = std::bit_cast<std::uint32_t>(((colour >> shift) & 255U) / 255.0f);
                for (unsigned j = 0; j < 32; j += 8) target.push_back(static_cast<char>(bits >> j));
            }
            target.append(cursor.readBytes(8));
        } else if (type != "cleardebugmarkers" || present) return Status::Omitted;
        if (!cursor.finished()) return Status::Rejected;
        output.swap(target);
        return Status::Converted;
    }
    case 325: {
        detail::PacketCursor cursor(body);
        cursor.var64();
        cursor.var32();
        const auto prefix = cursor.offset();
        const auto type = cursor.var32();
        constexpr std::string_view names[]{"clearoverrides", "removeoverride", "setintoverride", "setfloatoverride"};
        if (type > 3 || cursor.readString() != names[type]) return Status::Rejected;
        std::string target(body.substr(0, prefix));
        target.push_back(static_cast<char>(type));
        const auto value = cursor.offset();
        if (type == 3) cursor.finiteFloat();
        else if (type == 2) cursor.skip(4);
        if (!cursor.finished()) return Status::Rejected;
        target.append(body.substr(value));
        output.swap(target);
        return Status::Converted;
    }
    case 326: {
        detail::PacketCursor cursor(body);
        cursor.var64();
        const auto actor = body.substr(0, cursor.offset());
        const auto type = cursor.var32();
        if (type > 1 || cursor.signed32() != static_cast<std::int32_t>(type)) return Status::Rejected;
        std::string target(4, '\0');
        target[0] = static_cast<char>(type);
        target.append(actor);
        const auto position = cursor.offset();
        if (type == 0) {
            for (int i = 0; i < 3; ++i) cursor.finiteFloat();
        }
        if (!cursor.finished()) return Status::Rejected;
        target.append(body.substr(position));
        output.swap(target);
        return Status::Converted;
    }
    case 190:
        return preserve(ValidateLegacyEditorNetwork(body));
    case 300:
        return ValidateP2225CameraInstruction(body) ? Status::Preserved : Status::Omitted;
    case 341:
        return preserve(ValidateP2225LocatorBar(body));
    case 338: {
        const auto status = InspectP2168CameraSpline(body);
        return status == P2168OptionalBootstrapStatus::kValidated ? Status::Preserved
            : status == P2168OptionalBootstrapStatus::kUnsupported ? Status::Omitted : Status::Rejected;
    }
    default:
        return Status::Rejected;
    }
}

} // namespace magicstar::packet_adapters
