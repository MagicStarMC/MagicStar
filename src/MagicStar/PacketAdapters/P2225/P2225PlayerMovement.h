#ifndef MAGICSTAR_PACKET_ADAPTERS_LEGACY_P2225_PLAYER_MOVEMENT_H_
#define MAGICSTAR_PACKET_ADAPTERS_LEGACY_P2225_PLAYER_MOVEMENT_H_
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225PlayerMovementCodec.h"
namespace magicstar::packet_adapters {
namespace detail {
inline PlayerMovementConversionStatus inspectP2225MovePlayerBody(
    std::string_view body, P2225MovePlayerLayout& layout) {
  movement_detail::MovePlayerView view;
  auto status = movement_detail::ParseMovePlayer(body, view);
  if (status != PlayerMovementConversionStatus::Converted) return status;
  if (view.has_teleport != (view.mode == 2)) {
    return PlayerMovementConversionStatus::Unsupported;
  }
  layout = {view.presence_offset, view.mode, view.has_teleport};
  return PlayerMovementConversionStatus::Converted;
}
}  // namespace detail
[[nodiscard]] inline std::optional<P2225MovePlayerLayout>
validateP2225MovePlayerBody(std::string_view body) {
  P2225MovePlayerLayout layout;
  if (detail::inspectP2225MovePlayerBody(body, layout) !=
      PlayerMovementConversionStatus::Converted)
    return std::nullopt;
  return layout;
}
[[nodiscard]] inline PlayerMovementConversionStatus
convertP2225MovePlayerToP1001(std::string_view body, std::string& output) {
  return movement_detail::ConvertMovePlayer<
      movement_detail::WriteMovePlayerToP1001>(body, output);
}
[[nodiscard]] inline PlayerMovementConversionStatus
convertP2225MoveActorDeltaToP1001(std::string_view body, std::string& output) {
  return movement_detail::ConvertMoveActorDelta<
      movement_detail::WriteMoveActorDeltaToP1001>(body, output);
}
[[nodiscard]] inline PlayerMovementConversionStatus
convertP1001MovePlayerBodyToP2225(std::string_view body, std::string& output) {
  return movement_detail::ConvertP1001MovePlayerBodyToP2225(body, output);
}
[[nodiscard]] inline PlayerMovementConversionStatus
convertP1001MovePlayerFrameToP2225(std::string_view frame,
                                   std::string& output) {
  return movement_detail::ConvertP1001MovePlayerFrameToP2225(frame, output);
}
}  // namespace magicstar::packet_adapters
#endif  // MAGICSTAR_PACKET_ADAPTERS_LEGACY_P2225_PLAYER_MOVEMENT_H_
