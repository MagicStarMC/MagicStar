#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225PlayerMovement.h"
#include "MagicStar/PacketAdapters/P2225/P2225BlockUpdates.h"
#include "MagicStar/PacketAdapters/P975/P975ChunkDelivery.h"

namespace magicstar::packet_adapters {
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP975(
    std::uint32_t packet_id, std::string_view body, std::string& output) {
  return detail::ConvertBlockUpdate<detail::P975ChunkTarget>(packet_id, body, output);
}
// Bedrock_v1001 inherits the 975 MovePlayer/MoveEntityDelta serializers
// unchanged. Only these independently checked envelopes share the writers.
[[nodiscard]] inline PlayerMovementConversionStatus ConvertP2225MovePlayerToP975(
    std::string_view body, std::string& output) {
  return movement_detail::ConvertMovePlayer<movement_detail::WriteMovePlayerToP1001>(body, output);
}
[[nodiscard]] inline PlayerMovementConversionStatus ConvertP2225MoveActorDeltaToP975(
    std::string_view body, std::string& output) {
  return movement_detail::ConvertMoveActorDelta<movement_detail::WriteMoveActorDeltaToP1001>(body, output);
}
[[nodiscard]] inline PlayerMovementConversionStatus ConvertP975MovePlayerFrameToP2225(
    std::string_view frame, std::string& output) {
  return movement_detail::ConvertP1001MovePlayerFrameToP2225(frame, output);
}
} // namespace magicstar::packet_adapters
