#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/P671ActorDirectory.h"
#include "MagicStar/PacketAdapters/P120/P671LevelChunk.h"
#include "MagicStar/PacketAdapters/P120/P671Movement.h"
#include "MagicStar/PacketAdapters/P120/P671Packets.h"
#include "MagicStar/PacketAdapters/P120/P671Roster.h"
#include "MagicStar/PacketAdapters/P120/P671SelfMetadata.h"
#include "MagicStar/PacketAdapters/P120/P671SelfState.h"
#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"

namespace magicstar::packet_adapters {

// This table is deliberately independent of the 685/924 route tables.
// Classification is not admission, and this subset is not a complete join.
enum class P671WorldSend : std::uint8_t {
    Unsupported, StartGame, NativeRegistry, ActorDirectory, BiomeDirectory, InitialControl, Terrain, Text, Movement,
    InventoryDisplay, PlayerState, PlayerRoster, RecipeDisplay, WorldRules,
};

[[nodiscard]] constexpr P671WorldSend P671WorldSendKind(std::uint32_t packetId) {
    switch (packetId) {
    case 11: return P671WorldSend::StartGame;
    case 162: return P671WorldSend::NativeRegistry; // Not the native 2225 body on this wire.
    case kP671AvailableActorIdentifiersPacketId: return P671WorldSend::ActorDirectory;
    case 122: return P671WorldSend::BiomeDirectory;
    case 10: case 43: case 59: case 60: case 62: case 70: case 188:
        return P671WorldSend::InitialControl;
    case 21: case 58: case 121: case 174:
        return P671WorldSend::Terrain;
    case 9: return P671WorldSend::Text;
    case kP671SelfMovePacketId: case kP671SelfMotionPacketId: case kP671PredictionCorrectionPacketId:
        return P671WorldSend::Movement;
    case kP671SelfAttributesPacketId: case kP671SelfAbilitiesPacketId: case kP671SelfMetadataPacketId:
        return P671WorldSend::PlayerState;
    case kP671PlayerListPacketId: return P671WorldSend::PlayerRoster;
    case 31: case 32: case 48: case 49: case 50: case 145: return P671WorldSend::InventoryDisplay;
    case 52: case 199: return P671WorldSend::RecipeDisplay;
    case 72: return P671WorldSend::WorldRules;
    default: return P671WorldSend::Unsupported;
    }
}

struct P671DirectoryPublication {
    bool actors = false;
    bool biomes = false;

    [[nodiscard]] bool isPublished(P671WorldSend kind) const {
        return (kind == P671WorldSend::ActorDirectory && actors) ||
               (kind == P671WorldSend::BiomeDirectory && biomes);
    }

    [[nodiscard]] bool permits(P671WorldSend kind, bool initialWorldSent) const {
        switch (kind) {
        case P671WorldSend::ActorDirectory:
        case P671WorldSend::BiomeDirectory:
        case P671WorldSend::InventoryDisplay:
        case P671WorldSend::RecipeDisplay:
        case P671WorldSend::WorldRules:
        case P671WorldSend::PlayerState:
        case P671WorldSend::PlayerRoster:
        case P671WorldSend::InitialControl: return initialWorldSent;
        case P671WorldSend::Terrain:
        case P671WorldSend::Movement:
        case P671WorldSend::Text: return initialWorldSent && actors && biomes;
        default: return false; // StartGame and the native registry have separate handling.
        }
    }

    void publish(P671WorldSend kind) {
        if (kind == P671WorldSend::ActorDirectory) actors = true;
        if (kind == P671WorldSend::BiomeDirectory) biomes = true;
    }
};

// 671 vs 2225 marshals: gophertunnel 2fcfd735 / d483610. The scalar
// fields agree; spawn Y is unsigned-on-wire in 671 while the chunk-publisher
// position has signed X/Y/Z in both. This is not a generic bypass validator.
[[nodiscard]] inline bool ProjectP2225P671WorldControl(
    std::uint32_t packetId, std::string_view body, std::string& target) {
    detail::ChunkCursor cursor(body);
    std::string projected;
    switch (packetId) {
    case 10: case 62: case 70: {
        const auto value = cursor.Signed32();
        if ((packetId == 62 && (value < 0 || value > 6)) || (packetId == 70 && value < 0))
            return false;
        detail::AppendChunkSigned(projected, value);
        break;
    }
    case 43: {
        const auto type = cursor.Signed32();
        if (type < 0 || type > 1) return false;
        detail::AppendChunkSigned(projected, type);
        const auto oldPosition = [&] {
            const auto x = cursor.Signed32();
            const auto y = cursor.Signed32();
            const auto z = cursor.Signed32();
            detail::AppendChunkSigned(projected, x);
            wire::appendVarUInt32(projected, std::bit_cast<std::uint32_t>(y));
            detail::AppendChunkSigned(projected, z);
        };
        oldPosition();
        const auto dimension = cursor.Signed32();
        if (dimension < 0 || dimension > 2) return false;
        detail::AppendChunkSigned(projected, dimension);
        oldPosition();
        break;
    }
    case 59: case 188:
        for (unsigned i = 0; i < (packetId == 59 ? 1U : 5U); ++i)
            projected.push_back(static_cast<char>(cursor.Boolean()));
        break;
    case 60: {
        const auto difficulty = cursor.Var32();
        if (difficulty > 3) return false;
        wire::appendVarUInt32(projected, difficulty);
        break;
    }
    case 121: {
        for (int i = 0; i < 3; ++i) detail::AppendChunkSigned(projected, cursor.Signed32());
        wire::appendVarUInt32(projected, cursor.Var32());
        const auto countBytes = cursor.Take(4);
        if (!cursor.Valid()) return false;
        const auto count = wire::little32(countBytes);
        // Use the reviewed 671 reader bound, not the wider 2225 limit.
        if (count > 1024U || count > cursor.Remaining() / 2U) return false;
        detail::AppendChunkFixed32(projected, count);
        for (std::uint32_t i = 0; i < count && cursor.Valid(); ++i) {
            detail::AppendChunkSigned(projected, cursor.Signed32());
            detail::AppendChunkSigned(projected, cursor.Signed32());
        }
        break;
    }
    default: return false;
    }
    if (!cursor.Finished()) return false;
    target.swap(projected);
    return true;
}

// Actual 26.60 rules only. Filter newer identifiers, but preserve every field
// of a proven 671 rule; never turn a signed negative into an unsigned value.
[[nodiscard]] inline bool ProjectP2225P671GameRules(std::string_view body, std::string& target) {
    if (body.size() > 8192) return false;
    detail::PacketCursor cursor(body);
    const auto count = cursor.count(cursor.var32(), 3);
    std::array<std::string_view, 64> seen{};
    if (!cursor.valid() || count > seen.size()) return false;
    std::string rules;
    std::uint32_t retained = 0;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto start = cursor.offset();
        const auto name = cursor.readString();
        if (name.empty() || name.size() > 64 || std::find(seen.begin(), seen.begin() + i, name) != seen.begin() + i)
            return false;
        seen[i] = name;
        cursor.boolean(); // Preserve the native editable flag; no rule write is accepted.
        const auto type = cursor.var32();
        const auto valueAt = cursor.offset();
        std::uint32_t integer = 0;
        switch (type) {
        case 0: break; // Native optional value, not a legacy rule.
        case 1: cursor.boolean(); break;
        case 2: integer = cursor.little32(); break;
        case 3: cursor.finiteFloat(); break;
        default: return false;
        }
        if (!cursor.valid()) return false;
        if (name == "naturalregeneration" || name == "showcoordinates") {
            if (type != 1) return false;
            rules.append(body.substr(start, cursor.offset() - start));
        } else if (name == "playerssleepingpercentage") {
            if (type != 2 || std::bit_cast<std::int32_t>(integer) < 0) return false;
            rules.append(body.substr(start, valueAt - start));
            wire::appendVarUInt32(rules, integer);
        } else {
            continue;
        }
        ++retained;
    }
    if (!cursor.finished() || retained == 0) return false;
    std::string converted;
    wire::appendVarUInt32(converted, retained);
    converted.append(rules);
    target.swap(converted);
    return true;
}

// Both versions use a VarUInt32 slot, byte window and boolean select flag.
// The supported main hotbar width makes the only canonical body three bytes.
[[nodiscard]] inline bool ProjectP2225P671Hotbar(std::string_view body, std::string& target) {
    if (body.size() != 3 || static_cast<std::uint8_t>(body[0]) >= 9 || body[1] != 0 ||
        static_cast<std::uint8_t>(body[2]) > 1) return false;
    target.assign(body);
    return true;
}

[[nodiscard]] inline bool ProjectP2225P671ActorDirectory(std::string_view body, std::string& target) {
    if (body.size() > kP2225ChunkBodyBudget) return false;
    detail::StartGameCursor cursor(body);
    if (!detail::ReadNetworkNbtCompound(cursor) || !cursor.finished()) return false;
    target.assign(P671ActorDirectoryBody());
    return true;
}

} // namespace magicstar::packet_adapters
