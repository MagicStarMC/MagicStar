#pragma once

#include "P1001StartGameAdapter.h"

namespace magicstar::packet_adapters {

namespace detail {

// Network NBT shares the cursor's canonical varints and bounds checks. Keep a local
// depth budget, and validate floating values without decoding or rewriting tags.
[[nodiscard]] inline bool readP2225StartGameNbtPayload(StartGameCursor& cursor, std::uint8_t type, unsigned depth) {
    if (!cursor.valid() || depth >= 64) {
        return false;
    }
    auto arrayLength = [&cursor](std::uint32_t& length) {
        auto signedLength = cursor.signed32();
        if (signedLength < 0 || !cursor.valid()) {
            return false;
        }
        length = cursor.count(static_cast<std::uint32_t>(signedLength), 1);
        return cursor.valid();
    };
    switch (type) {
    case 1: cursor.skip(1); break;
    case 2: cursor.skip(2); break;
    case 3: (void)cursor.var32(); break;
    case 4: cursor.var64(); break;
    case 5: cursor.finiteFloat(); break;
    case 6: {
        auto low = static_cast<std::uint64_t>(cursor.little32());
        auto high = static_cast<std::uint64_t>(cursor.little32());
        if (!std::isfinite(std::bit_cast<double>(low | (high << 32)))) {
            return false;
        }
        break;
    }
    case 7: {
        std::uint32_t length = 0;
        if (!arrayLength(length)) {
            return false;
        }
        cursor.skip(length);
        break;
    }
    case 8: cursor.string(); break;
    case 9: {
        auto elementType = cursor.byte();
        std::uint32_t length = 0;
        if (!arrayLength(length) || elementType > 12 || (elementType == 0 && length != 0)) {
            return false;
        }
        for (std::uint32_t index = 0; index < length; ++index) {
            if (!readP2225StartGameNbtPayload(cursor, elementType, depth + 1)) {
                return false;
            }
        }
        break;
    }
    case 10:
        while (cursor.valid()) {
            auto childType = cursor.byte();
            if (childType == 0) {
                break;
            }
            cursor.string();
            if (!readP2225StartGameNbtPayload(cursor, childType, depth + 1)) {
                return false;
            }
        }
        break;
    case 11:
    case 12: {
        std::uint32_t length = 0;
        if (!arrayLength(length)) {
            return false;
        }
        for (std::uint32_t index = 0; index < length && cursor.valid(); ++index) {
            if (type == 11) {
                (void)cursor.var32();
            } else {
                cursor.var64();
            }
        }
        break;
    }
    default: return false;
    }
    return cursor.valid();
}

[[nodiscard]] inline bool readP2225StartGameCompound(StartGameCursor& cursor) {
    if (cursor.byte() != 10) {
        return false;
    }
    cursor.string();
    return readP2225StartGameNbtPayload(cursor, 10, 0);
}

} // namespace detail

// Independently follows the pinned gophertunnel b36ddade9b46 (p2168) and
// 312cf3a12c0e (p2225) StartGame/ServerJoinInformation wire schemas.
// Bodies only; unchanged fields retain their original encodings and values.
[[nodiscard]] inline StartGameConversionStatus convertP2225StartGameToP2168(
    std::string_view body,
    std::string& output
) {
    if (body.size() > kStartGameBodyBudget) {
        return StartGameConversionStatus::CapacityExceeded;
    }
    detail::StartGameCursor cursor(body);
    cursor.var64(); // EntityUniqueID
    cursor.var64(); // EntityRuntimeID
    cursor.vars(1); // PlayerGameMode
    for (unsigned index = 0; index < 5; ++index) {
        cursor.finiteFloat(); // Position, pitch and yaw
    }
    cursor.skip(10); // Seed and biome type
    cursor.string();
    cursor.vars(3); // Dimension, generator and world game mode
    cursor.booleans(1); // Hardcore
    cursor.vars(4); // Difficulty and spawn coordinates
    cursor.booleans(1); // AchievementsDisabled
    cursor.vars(1); // EditorWorldType
    cursor.booleans(2); // CreatedInEditor, ExportedFromEditor
    auto migrationOffset = cursor.offset();
    auto migration = cursor.byte();
    cursor.vars(2); // DayCycleLockTime, EducationEditionOffer
    cursor.booleans(1); // EducationFeaturesEnabled
    cursor.string();
    cursor.finiteFloat(); // RainLevel
    cursor.finiteFloat(); // LightningLevel
    cursor.booleans(3); // Platform content, multiplayer and LAN
    cursor.vars(2); // Broadcast modes
    cursor.booleans(2); // Commands and texture pack required
    auto gameRuleCount = cursor.count(cursor.var32(), 3);
    for (std::uint32_t index = 0; index < gameRuleCount && cursor.valid(); ++index) {
        cursor.string();
        cursor.booleans(1);
        switch (cursor.var32()) {
        case 0: break;
        case 1: cursor.booleans(1); break;
        case 2: cursor.skip(4); break;
        case 3: cursor.finiteFloat(); break;
        default: return StartGameConversionStatus::InvalidCanonicalBody;
        }
    }
    auto experimentCount = cursor.count(cursor.little32(), 2);
    for (std::uint32_t index = 0; index < experimentCount && cursor.valid(); ++index) {
        cursor.string();
        cursor.booleans(1);
    }
    cursor.booleans(3); // ExperimentsPreviouslyToggled, BonusChest, StartWithMap
    cursor.skip(5); // Byte PlayerPermissions and LE32 tick radius
    cursor.booleans(10); // Pack/template, villager, persona, skins and emote settings
    cursor.string(); // BaseGameVersion
    cursor.skip(8); // Limited world dimensions
    cursor.booleans(1); // NewNether
    cursor.string(); // Education URI button name
    cursor.string(); // Education URI link
    if (cursor.boolean()) {
        cursor.booleans(1); // ForceExperimentalGameplay
    }
    auto chatRestriction = cursor.byte();
    cursor.booleans(1); // DisablePlayerInteractions
    cursor.vars(1); // ServerEditorConnectionPolicy
    cursor.booleans(1); // AllowAnonymousBlockDropsInEditorWorlds
    cursor.string(); // LevelID
    cursor.string(); // WorldName
    cursor.string(); // TemplateContentIdentity
    cursor.booleans(1); // Trial
    cursor.vars(1); // RewindHistorySize
    cursor.booleans(1); // ServerAuthoritativeBlockBreaking
    cursor.skip(8); // Time
    cursor.vars(1); // EnchantmentSeed
    auto blockCount = cursor.count(cursor.var32(), 4);
    for (std::uint32_t index = 0; index < blockCount && cursor.valid(); ++index) {
        cursor.string();
        if (!detail::readP2225StartGameCompound(cursor)) {
            return StartGameConversionStatus::InvalidCanonicalBody;
        }
    }
    cursor.string(); // MultiPlayerCorrelationID
    cursor.booleans(1); // ServerAuthoritativeInventory
    cursor.string(); // GameVersion
    if (!detail::readP2225StartGameCompound(cursor)) {
        return StartGameConversionStatus::InvalidCanonicalBody;
    }
    cursor.skip(24); // Checksum and template UUID
    cursor.booleans(3); // Client generation, block network ID hashes, authoritative sound

    bool presence = false;
    bool richPresence = false;
    std::size_t richPresenceOffset = 0;
    if (cursor.boolean()) { // ServerJoinInformation
        if (cursor.boolean()) { // GatheringJoinInfo
            cursor.skip(16); // ExperienceID
            cursor.string(); // ExperienceName
            if (cursor.boolean()) {
                cursor.skip(16); // ExperienceWorldID
            }
            if (cursor.boolean()) {
                cursor.string(); // ExperienceWorldName
            }
            cursor.string(); // CreatorID
            if (cursor.boolean()) {
                cursor.skip(16); // TargetID
            }
            if (cursor.boolean()) {
                cursor.string(); // ScenarioID
            }
            if (cursor.boolean()) {
                cursor.string(); // ServerID
            }
        }
        if (cursor.boolean()) { // StoreEntryPointInfo
            cursor.string();
            cursor.string();
        }
        presence = cursor.boolean();
        if (presence) {
            richPresenceOffset = cursor.offset();
            richPresence = cursor.boolean();
            if (richPresence) {
                cursor.string();
            }
        }
    }
    for (unsigned index = 0; index < 4; ++index) {
        cursor.string(); // ServerID, ScenarioID, WorldID, OwnerID
    }
    if (!cursor.finished() || chatRestriction > 2) {
        return StartGameConversionStatus::InvalidCanonicalBody;
    }
    // p2168 cannot represent an applied migration or an absent required rich ID.
    if (migration != 0 || (presence && !richPresence)) {
        return StartGameConversionStatus::UnsupportedWorld;
    }

    // Build separately so failures leave output intact, even when body aliases it.
    // Removing migration offsets the one-byte growth of the PresenceInfo layout.
    std::string converted;
    converted.reserve(body.size());
    converted.append(body.substr(0, migrationOffset));
    if (presence) {
        converted.append(body.substr(migrationOffset + 1, richPresenceOffset - migrationOffset - 1));
        converted.append(2, '\0'); // Absent ExperienceName and WorldName
        converted.append(body.substr(richPresenceOffset + 1));
    } else {
        converted.append(body.substr(migrationOffset + 1));
    }
    output.swap(converted);
    return StartGameConversionStatus::Converted;
}

} // namespace magicstar::packet_adapters
