#ifndef MAGICSTAR_PACKET_ADAPTERS_P2225_MOVEMENT_REQUESTS_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2225_MOVEMENT_REQUESTS_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "MagicStar/PacketAdapters/P1001/P1001StartGameAdapter.h"
#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters {

struct P2225PlayerActionBody {
  std::uint64_t runtime_id;
  std::int32_t action;

  [[nodiscard]] bool clientAction() const {
    // InternalUpdate and enum sentinels never come from player input.
    return action >= 0 && action <= 37;
  }
};

[[nodiscard]] inline std::optional<P2225PlayerActionBody> ReadP2225PlayerActionBody(
    std::string_view body) {
  std::size_t offset = 0;
  const auto runtime = wire::readVarUInt<std::uint64_t>(body, offset);
  if (!runtime) return std::nullopt;
  detail::StartGameCursor cursor(body.substr(offset));
  const auto action = cursor.signed32();
  for (unsigned field = 0; field < 7; ++field) cursor.signed32();
  if (!cursor.finished()) return std::nullopt;
  return P2225PlayerActionBody{*runtime, action};
}

template <unsigned ActorFlagCount>
[[nodiscard]] inline std::optional<std::size_t> ReadMovementPredictionFlagsSize(std::string_view body) {
  std::size_t offset = 0;
  if (!wire::readBitset<ActorFlagCount>(body, offset)) return std::nullopt;
  detail::StartGameCursor cursor(body.substr(offset));
  for (unsigned field = 0; field < 12; ++field) cursor.finiteFloat();
  // This unique ID identifies the predicted actor, which may be a vehicle.
  cursor.var64();
  cursor.boolean();
  if (!cursor.finished()) return std::nullopt;
  return offset;
}

template <unsigned ActorFlagCount = 131>
[[nodiscard]] inline bool ValidateP2225MovementPredictionSyncBody(std::string_view body) {
  return ReadMovementPredictionFlagsSize<ActorFlagCount>(body).has_value();
}

}  // namespace magicstar::packet_adapters
#endif  // MAGICSTAR_PACKET_ADAPTERS_P2225_MOVEMENT_REQUESTS_H_
