#pragma once

#include "MagicStar/PacketAdapters/P1001StartGameAdapter.h"
#include "MagicStar/PacketAdapters/PacketWire.h"

namespace magicstar::packet_adapters {

struct P2225StartGameRegistryFields {
    std::uint64_t checksum = 0;
    std::uint32_t blockProperties = 0;
    bool hashes = false;
};
inline constexpr std::uint64_t kP1001BlockStateChecksum = 17428865979533043624ULL;

// Registry output describes the source; target metadata comes from the exact native1001 oracle.
[[nodiscard]] inline StartGameConversionStatus convertP2225StartGameToP1001(
    std::string_view body, std::string& output, P2225StartGameRegistryFields& registry
) {
    if (body.size() > kStartGameBodyBudget) { return StartGameConversionStatus::CapacityExceeded; }
    detail::StartGameCursor cursor(body);
    std::string converted;
    converted.reserve(body.size());
    std::size_t copied = 0;
    auto copyThrough = [&](std::size_t end) {
        auto length = end - copied;
        if (length > kStartGameBodyBudget - converted.size()) { return false; }
        converted.append(body.substr(copied, length));
        copied = end;
        return true;
    };
    cursor.var64();
    cursor.var64();
    cursor.vars(1);
    for (unsigned index = 0; index < 5; ++index) { cursor.finiteFloat(); }
    cursor.skip(10);
    cursor.string();
    cursor.vars(3);
    cursor.booleans(1);
    cursor.vars(4);
    cursor.booleans(1);
    auto editorWorld = cursor.signed32();
    auto created = cursor.boolean();
    auto exported = cursor.boolean();
    auto migrationOffset = cursor.offset();
    auto migration = cursor.byte();
    if (!copyThrough(migrationOffset)) { return StartGameConversionStatus::CapacityExceeded; }
    copied = cursor.offset();
    cursor.vars(1);
    auto educationOffer = cursor.var32();
    auto educationFeatures = cursor.boolean();
    cursor.string();
    cursor.finiteFloat();
    cursor.finiteFloat();
    cursor.booleans(3);
    cursor.vars(2);
    cursor.booleans(2);
    auto rules = cursor.count(cursor.var32(), 3);
    for (std::uint32_t index = 0; index < rules && cursor.valid(); ++index) {
        cursor.string();
        cursor.booleans(1);
        switch (cursor.var32()) {
        case 1: cursor.booleans(1); break;
        case 2: {
            auto valueOffset = cursor.offset();
            auto value = cursor.little32();
            if (!copyThrough(valueOffset)) { return StartGameConversionStatus::CapacityExceeded; }
            std::string encoded;
            wire::appendVarUInt32(encoded, value);
            if (encoded.size() > kStartGameBodyBudget - converted.size()) {
                return StartGameConversionStatus::CapacityExceeded;
            }
            converted.append(encoded);
            copied = cursor.offset();
            break;
        }
        case 3: cursor.finiteFloat(); break;
        default: return StartGameConversionStatus::InvalidCanonicalBody;
        }
    }
    auto experiments = cursor.count(cursor.little32(), 2);
    for (std::uint32_t index = 0; index < experiments && cursor.valid(); ++index) {
        cursor.string();
        cursor.booleans(1);
    }
    cursor.booleans(3);
    auto permissionOffset = cursor.offset();
    auto permission = cursor.byte();
    if (!copyThrough(permissionOffset)) { return StartGameConversionStatus::CapacityExceeded; }
    if (converted.size() == kStartGameBodyBudget) { return StartGameConversionStatus::CapacityExceeded; }
    converted.push_back(static_cast<char>(permission << 1));
    copied = cursor.offset();
    cursor.skip(4);
    cursor.booleans(10);
    cursor.string();
    cursor.skip(8);
    cursor.booleans(1);
    cursor.string();
    cursor.string();
    if (cursor.boolean()) { cursor.booleans(1); }
    auto chatRestriction = cursor.byte();
    cursor.booleans(1);
    cursor.vars(1); // Editor policy exists in both schemas.
    cursor.booleans(1); // Anonymous editor drops exists in both schemas.
    cursor.string();
    cursor.string();
    cursor.string();
    cursor.booleans(1);
    cursor.vars(1);
    cursor.booleans(1);
    cursor.skip(8);
    cursor.vars(1);
    auto blocksOffset = cursor.offset();
    auto blocks = cursor.count(cursor.var32(), 4);
    for (std::uint32_t index = 0; index < blocks && cursor.valid(); ++index) {
        cursor.string();
        detail::ReadLegacyNetworkNbtCompound(cursor);
    }
    if (!copyThrough(blocksOffset)) { return StartGameConversionStatus::CapacityExceeded; }
    if (converted.size() == kStartGameBodyBudget) { return StartGameConversionStatus::CapacityExceeded; }
    converted.push_back('\0');
    copied = cursor.offset();
    cursor.string();
    cursor.booleans(1);
    cursor.string();
    detail::ReadLegacyNetworkNbtCompound(cursor);
    auto checksumOffset = cursor.offset();
    std::uint64_t checksum = 0;
    for (unsigned shift = 0; shift < 64; shift += 8) {
        checksum |= static_cast<std::uint64_t>(cursor.byte()) << shift;
    }
    if (!copyThrough(checksumOffset)) { return StartGameConversionStatus::CapacityExceeded; }
    if (converted.size() > kStartGameBodyBudget - 8) { return StartGameConversionStatus::CapacityExceeded; }
    for (unsigned shift = 0; shift < 64; shift += 8) {
        converted.push_back(static_cast<char>(kP1001BlockStateChecksum >> shift));
    }
    copied = cursor.offset();
    cursor.skip(16);
    auto generationOffset = cursor.offset();
    cursor.booleans(1);
    auto hashes = cursor.boolean();
    cursor.booleans(1);
    auto loggingOffset = cursor.offset();
    if (!copyThrough(loggingOffset)) { return StartGameConversionStatus::CapacityExceeded; }
    if (cursor.valid()) { converted[converted.size() - (loggingOffset - generationOffset)] = '\0'; }
    if (converted.size() == kStartGameBodyBudget) { return StartGameConversionStatus::CapacityExceeded; }
    converted.push_back('\0'); // p1001's obsolete Education chat logging field.
    detail::ReadLegacyStartGameJoinInformation(cursor);
    for (unsigned index = 0; index < 4; ++index) { cursor.string(); }
    if (!cursor.finished() || chatRestriction > 2 || permission > 3) {
        return StartGameConversionStatus::InvalidCanonicalBody;
    }
    if (editorWorld != 0 || created || exported || migration != 0 || educationOffer != 0 || educationFeatures) {
        return StartGameConversionStatus::UnsupportedWorld;
    }
    if (!hashes) { return StartGameConversionStatus::UnsupportedPalette; }
    if (!copyThrough(body.size())) { return StartGameConversionStatus::CapacityExceeded; }
    output.swap(converted);
    registry = {checksum, blocks, hashes};
    return StartGameConversionStatus::Converted;
}

} // namespace magicstar::packet_adapters
