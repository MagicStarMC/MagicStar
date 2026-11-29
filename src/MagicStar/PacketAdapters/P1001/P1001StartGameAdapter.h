#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/StartGameContract.h"
#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"

namespace magicstar::packet_adapters {

namespace detail {

inline void ReadLegacyStartGameJoinInformation(PacketCursor& cursor) {
    if (!cursor.boolean()) {
        return;
    }
    if (cursor.boolean()) { // GatheringJoinInfo
        cursor.skip(16);
        cursor.string();
        cursor.skip(16);
        cursor.string();
        cursor.string();
        cursor.skip(16);
        cursor.string();
        cursor.string();
    }
    if (cursor.boolean()) { // StoreEntryPointInfo
        cursor.string();
        cursor.string();
    }
    if (cursor.boolean()) { // PresenceInfo
        cursor.string();
        cursor.string();
    }
}

} // namespace detail

// Independently implemented from the two pinned StartGame schemas in THIRD_PARTY_NOTICES.md.
// Bodies only: BDS retains ownership of packet headers, batching, compression and encryption.
[[nodiscard]] inline StartGameConversionStatus convertP975StartGameToP1001(
    std::string_view canonicalBody,
    std::string& convertedBody
) {
    if (canonicalBody.size() > kStartGameBodyBudget - 3) {
        return StartGameConversionStatus::CapacityExceeded;
    }
    detail::PacketCursor cursor(canonicalBody);
    cursor.var64(); // EntityUniqueID, EntityRuntimeID and PlayerGameMode
    cursor.var64();
    cursor.vars(1);
    for (unsigned index = 0; index < 5; ++index) {
        cursor.finiteFloat(); // Position, pitch and yaw
    }
    cursor.skip(10); // Seed and biome type
    cursor.string();
    cursor.vars(3); // Dimension, generator and world game mode
    cursor.booleans(1); // Hardcore
    cursor.vars(4); // Difficulty and the three spawn coordinates
    cursor.booleans(1); // AchievementsDisabled
    auto editorWorldType = cursor.signed32();
    auto createdInEditor = cursor.boolean();
    auto exportedFromEditor = cursor.boolean();
    cursor.vars(1); // DayCycleLockTime
    auto educationOffer = cursor.signed32();
    auto educationFeatures = cursor.boolean();
    cursor.string(); // EducationProductID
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
        case 1: cursor.booleans(1); break;
        case 2: cursor.vars(1); break;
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
    cursor.vars(1); // Permissions
    cursor.skip(4); // Tick radius
    cursor.booleans(10); // Pack/template, villager, persona, skins and emote settings
    cursor.string(); // BaseGameVersion
    cursor.skip(8); // Limited world width and depth
    cursor.booleans(1); // NewNether
    cursor.string(); // Education URI button name
    cursor.string(); // Education URI link
    if (cursor.boolean()) {
        cursor.booleans(1); // Optional ForceExperimentalGameplay
    }
    auto chatRestriction = cursor.byte();
    cursor.booleans(1); // DisablePlayerInteractions
    auto editorFieldsOffset = cursor.offset();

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
        detail::ReadLegacyNetworkNbtCompound(cursor);
    }
    cursor.string(); // MultiplayerCorrelationID
    cursor.booleans(1); // ServerAuthoritativeInventory
    cursor.string(); // GameVersion
    detail::ReadLegacyNetworkNbtCompound(cursor); // PropertyData
    cursor.skip(24); // Block state checksum and template UUID
    auto clientGenerationOffset = cursor.offset();
    cursor.booleans(1); // Client generation
    auto blockIdsAreHashes = cursor.boolean();
    cursor.booleans(1); // Authoritative sound
    auto chatLoggingOffset = cursor.offset();
    detail::ReadLegacyStartGameJoinInformation(cursor);
    for (unsigned index = 0; index < 4; ++index) {
        cursor.string(); // ServerID, ScenarioID, WorldID, OwnerID
    }
    if (!cursor.finished() || chatRestriction > 2) {
        return StartGameConversionStatus::InvalidCanonicalBody;
    }
    // p975 has no equivalent policy/logging values. Only vanilla non-editor, non-Education defaults are safe.
    if (editorWorldType != 0 || createdInEditor || exportedFromEditor || educationOffer != 0 || educationFeatures) {
        return StartGameConversionStatus::UnsupportedWorld;
    }
    if (!blockIdsAreHashes) {
        // Sequential IDs need an explicit target palette mapping; changing only this flag would corrupt chunk identity.
        return StartGameConversionStatus::UnsupportedPalette;
    }
    std::string expanded;
    expanded.reserve(canonicalBody.size() + 3);
    expanded.append(canonicalBody.substr(0, editorFieldsOffset));
    expanded.append(2, '\0'); // Varint32 policy 0, anonymous editor drops false
    expanded.append(canonicalBody.substr(editorFieldsOffset, chatLoggingOffset - editorFieldsOffset));
    expanded.push_back('\0'); // Education chat logging false
    expanded.append(canonicalBody.substr(chatLoggingOffset));
    // Cross-version terrain synthesis is unverified; use authoritative server chunks until its semantics are proven.
    expanded[clientGenerationOffset + 2] = '\0';
    convertedBody.swap(expanded);
    return StartGameConversionStatus::Converted;
}

} // namespace magicstar::packet_adapters
