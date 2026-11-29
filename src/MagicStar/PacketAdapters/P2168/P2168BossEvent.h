#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_BOSS_EVENT_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_BOSS_EVENT_H_

#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

namespace magicstar::packet_adapters {

enum class P2168BossEventStatus { kConverted, kOmittedRequest, kMalformed };

namespace detail {

[[nodiscard]] inline std::optional<std::uint8_t> ReadBossEventAction(
    std::string_view tail) {
  constexpr std::size_t kMaxNameBytes = 256;
  P2225InventoryCursor cursor(tail);
  const auto action = cursor.byte();
  const auto name = cursor.slice();
  const auto filtered_name = cursor.slice();
  cursor.take(4);
  const auto color = cursor.byte();
  const auto overlay = cursor.byte();
  if (!cursor.finished() || action > 8 || color > 7 || overlay > 4 ||
      name.size() > kMaxNameBytes || filtered_name.size() > kMaxNameBytes) {
    return std::nullopt;
  }
  return action;
}

[[nodiscard]] inline bool IsBossEventRequest(std::uint8_t action) {
  return action == 1 || action == 3 || action == 8;
}

}  // namespace detail

[[nodiscard]] inline P2168BossEventStatus ConvertP2225BossEventToP2168(
    std::string_view body, std::string& target) {
  std::size_t offset = 0;
  if (!wire::readVarUInt<std::uint64_t>(body, offset)) {
    return P2168BossEventStatus::kMalformed;
  }
  const auto action = detail::ReadBossEventAction(body.substr(offset));
  if (!action) return P2168BossEventStatus::kMalformed;
  if (detail::IsBossEventRequest(*action)) {
    return P2168BossEventStatus::kOmittedRequest;
  }
  std::string converted(body);
  // 2168's default player ID is zero for server notifications.
  converted.insert(offset, 1, '\0');
  target.swap(converted);
  return P2168BossEventStatus::kConverted;
}

[[nodiscard]] inline bool ConvertP2168BossEventToP2225(
    std::string_view body, std::int64_t player_unique_id, std::string& target) {
  std::size_t offset = 0;
  if (!wire::readVarUInt<std::uint64_t>(body, offset)) return false;
  const auto player_offset = offset;
  const auto player = wire::readVarUInt<std::uint64_t>(body, offset);
  constexpr std::int64_t kInvalidActorId = -1;
  if (!player || player_unique_id == kInvalidActorId ||
      std::bit_cast<std::int64_t>((*player >> 1) ^
                                  (std::uint64_t{0} - (*player & 1U))) !=
          player_unique_id) {
    return false;
  }
  const auto action = detail::ReadBossEventAction(body.substr(offset));
  if (!action || !detail::IsBossEventRequest(*action)) return false;
  std::string converted(body.substr(0, player_offset));
  converted.append(body.substr(offset));
  target.swap(converted);
  return true;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_BOSS_EVENT_H_
