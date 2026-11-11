#pragma once

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters {

enum class StartGameConversionStatus {
    Converted,
    InvalidCanonicalBody,
    UnsupportedWorld,
    CapacityExceeded,
    UnsupportedPalette,
};

// A local allocation budget, not a protocol limit. This adapter is for the pinned p975/p1001 pair only.
inline constexpr std::size_t kStartGameBodyBudget = 8U * 1024U * 1024U;

namespace detail {

class StartGameCursor {
public:
    explicit StartGameCursor(std::string_view body) : mBody(body) {}

    [[nodiscard]] bool valid() const { return mValid; }
    [[nodiscard]] bool finished() const { return mValid && mOffset == mBody.size(); }
    [[nodiscard]] std::size_t offset() const { return mOffset; }

    void skip(std::size_t length) {
        if (!mValid || length > mBody.size() - mOffset) {
            mValid = false;
            return;
        }
        mOffset += length;
    }

    std::uint8_t byte() {
        if (!mValid || mOffset == mBody.size()) {
            mValid = false;
            return 0;
        }
        return static_cast<std::uint8_t>(mBody[mOffset++]);
    }

    bool boolean() {
        auto value = byte();
        if (value > 1) {
            mValid = false;
        }
        return value == 1;
    }

    void booleans(std::size_t count) {
        for (std::size_t index = 0; index < count; ++index) {
            (void)boolean();
        }
    }

    std::uint32_t var32() { return static_cast<std::uint32_t>(unsignedVar(32)); }
    void var64() { (void)unsignedVar(64); }

    std::int32_t signed32() {
        auto value = var32();
        return std::bit_cast<std::int32_t>((value >> 1) ^ (0U - (value & 1U)));
    }

    void vars(std::size_t count) {
        for (std::size_t index = 0; index < count; ++index) {
            (void)var32();
        }
    }

    void string() { skip(var32()); }

    void finiteFloat() {
        auto bits = little32();
        if (!std::isfinite(std::bit_cast<float>(bits))) {
            mValid = false;
        }
    }

    std::uint32_t little32() {
        std::uint32_t value = 0;
        for (unsigned shift = 0; shift < 32; shift += 8) {
            value |= static_cast<std::uint32_t>(byte()) << shift;
        }
        return value;
    }

    // Every selected repeated element consumes at least minimumBytes bytes.
    std::uint32_t count(std::uint32_t value, std::size_t minimumBytes) {
        if (!mValid || value > (mBody.size() - mOffset) / minimumBytes) {
            mValid = false;
            return 0;
        }
        return value;
    }

    void compound() {
        if (byte() != 10) {
            mValid = false;
            return;
        }
        string();
        nbtPayload(10, 0);
    }

    void joinInformation() {
        if (!boolean()) {
            return;
        }
        if (boolean()) { // GatheringJoinInfo
            skip(16);
            string();
            skip(16);
            string();
            string();
            skip(16);
            string();
            string();
        }
        if (boolean()) { // StoreEntryPointInfo
            string();
            string();
        }
        if (boolean()) { // PresenceInfo
            string();
            string();
        }
    }

private:
    std::uint64_t unsignedVar(unsigned bits) {
        std::uint64_t value = 0;
        for (unsigned shift = 0; shift < bits; shift += 7) {
            auto next = byte();
            auto payload = static_cast<std::uint64_t>(next & 0x7fU);
            if (!mValid || (bits - shift < 7 && payload >= (std::uint64_t{1} << (bits - shift)))) {
                mValid = false;
                return 0;
            }
            value |= payload << shift;
            if ((next & 0x80U) == 0) {
                if (shift != 0 && payload == 0) {
                    mValid = false;
                }
                return value;
            }
        }
        mValid = false;
        return 0;
    }

    std::uint32_t nbtCount() {
        auto length = signed32();
        if (length < 0) {
            mValid = false;
            return 0;
        }
        return count(static_cast<std::uint32_t>(length), 1);
    }

    void nbtPayload(std::uint8_t type, unsigned depth) {
        // Depth is a local stack budget. All nonempty elements must also consume input bytes.
        if (!mValid || depth >= 64) {
            mValid = false;
            return;
        }
        switch (type) {
        case 1: skip(1); break;
        case 2: skip(2); break;
        case 3: (void)var32(); break;
        case 4: var64(); break;
        case 5: skip(4); break;
        case 6: skip(8); break;
        case 7: skip(nbtCount()); break;
        case 8: string(); break;
        case 9: {
            auto elementType = byte();
            auto length = nbtCount();
            if (elementType > 12 || (elementType == 0 && length != 0)) {
                mValid = false;
                break;
            }
            for (std::uint32_t index = 0; index < length && mValid; ++index) {
                nbtPayload(elementType, depth + 1);
            }
            break;
        }
        case 10:
            while (mValid) {
                auto childType = byte();
                if (!mValid || childType == 0) {
                    break;
                }
                string();
                nbtPayload(childType, depth + 1);
            }
            break;
        case 11: {
            auto length = nbtCount();
            for (std::uint32_t index = 0; index < length && mValid; ++index) {
                (void)var32();
            }
            break;
        }
        case 12: {
            auto length = nbtCount();
            for (std::uint32_t index = 0; index < length && mValid; ++index) {
                var64();
            }
            break;
        }
        default: mValid = false; break;
        }
    }

    std::string_view mBody;
    std::size_t mOffset = 0;
    bool mValid = true;
};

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
    detail::StartGameCursor cursor(canonicalBody);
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
        cursor.compound();
    }
    cursor.string(); // MultiplayerCorrelationID
    cursor.booleans(1); // ServerAuthoritativeInventory
    cursor.string(); // GameVersion
    cursor.compound(); // PropertyData
    auto blockRegistryChecksumOffset = cursor.offset();
    cursor.skip(24); // Block state checksum and template UUID
    auto clientGenerationOffset = cursor.offset();
    cursor.booleans(1); // Client generation
    auto blockIdsAreHashes = cursor.boolean();
    cursor.booleans(1); // Authoritative sound
    auto chatLoggingOffset = cursor.offset();
    cursor.joinInformation();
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
    // The registries differ across versions. Hash IDs retain state identity;
    // zero omits the optional whole-registry comparison, as documented by the public protocol implementations.
    expanded.replace(blockRegistryChecksumOffset + 2, 8, 8, '\0');
    // Cross-version terrain synthesis is unverified; use authoritative server chunks until its semantics are proven.
    expanded[clientGenerationOffset + 2] = '\0';
    convertedBody.swap(expanded);
    return StartGameConversionStatus::Converted;
}

} // namespace magicstar::packet_adapters
