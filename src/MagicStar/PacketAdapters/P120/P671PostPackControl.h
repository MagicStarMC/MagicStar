#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/PacketAdapters/Common/LegacyInitialLoading.h"
#include "MagicStar/PacketAdapters/P944/P944ChunkDelivery.h"

namespace magicstar::packet_adapters {

// Cloudburst 7163a6a, RespawnSerializer_v388 through 2225. Only the server
// may omit the actor identity by writing zero. The client must echo its own.
[[nodiscard]] inline bool IsP120ServerRespawn(std::string_view body, std::uint64_t announcedRuntime) {
    const auto respawn = ReadBootstrapRespawn(body);
    return announcedRuntime && respawn && respawn->state <= 1 &&
           (!respawn->player_runtime_id || respawn->player_runtime_id == announcedRuntime);
}

[[nodiscard]] inline bool AcceptP120InitialRespawn(
    LegacyInitialLoading& loading, std::string_view frame, std::uint64_t announcedRuntime) {
    if (!loading.awaitingRespawn() || !frame.starts_with('\x2d') ||
        !ValidateAnnouncedPlayerRequest(45, frame.substr(1), announcedRuntime)) return false;
    loading.confirmRespawn();
    return true;
}

enum class P671PostPackControl : std::uint8_t { Radius, Initialised };

// 671 and 2225 agree on the packet bodies. The 671 reference for the
// one-byte MaxRadius is PMMP BedrockProtocol 30.0.0+bedrock-1.20.80.
// A validated frame is not authorised by this reader; the caller supplies
// the current authenticated BDS player, never a runtime ID from the client.
[[nodiscard]] inline std::optional<P671PostPackControl> InspectP671PostPackControl(
    std::string_view frame, std::uint64_t currentRuntime, bool playerSpawnSent, bool initialisedForwarded) {
    if (currentRuntime == 0) return std::nullopt;
    BootstrapControlFrame control;
    if (InspectBootstrapControlFrame(frame, control) != BootstrapControlStatus::kValidated ||
        control.header != control.packet_id) return std::nullopt;
    if (control.packet_id == 69) return P671PostPackControl::Radius;
    if (control.packet_id == 113 && playerSpawnSent && !initialisedForwarded &&
        control.player_runtime_id == currentRuntime) return P671PostPackControl::Initialised;
    return std::nullopt;
}

[[nodiscard]] inline bool IsP671NativePlayerSpawn(std::string_view body) {
    return body == std::string_view("\0\0\0\x03", 4); // Match the actual BDS PlayStatus, not an invented receipt.
}

// Both target protocols use this existing translation from a legacy
// center-first request. Bound this experimental route to the reviewed reader
// limit before making any copies. BDS still owns current-world range checks.
[[nodiscard]] inline bool ProjectP671SubChunkRequestToP2225(
    std::string_view frame, std::string& output) {
    constexpr std::uint32_t maxOffsets = 1024;
    if (frame.size() > 2U + 4U * 5U + 4U + maxOffsets * 3U) return false;
    detail::ChunkCursor cursor(frame);
    if (cursor.Var32() != 175) return false;
    const auto dimension = cursor.Signed32();
    if (dimension < 0 || dimension > 2) return false;
    for (unsigned axis = 0; axis < 3; ++axis) (void)cursor.Signed32();
    const auto countBytes = cursor.Take(4);
    if (!cursor.Valid()) return false;
    const auto count = wire::little32(countBytes);
    if (count == 0 || count > maxOffsets || cursor.Remaining() != count * 3U) return false;
    return ConvertP944SubChunkRequestToP2225(frame, output) == P2225ChunkConversionStatus::Converted;
}

} // namespace magicstar::packet_adapters
