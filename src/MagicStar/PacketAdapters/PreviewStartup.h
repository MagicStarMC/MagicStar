#pragma once

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/PreviewWireModel.h"
#include "MagicStar/PacketAdapters/p2225_start_game_reader.h"
#include "MagicStar/PacketAdapters/resource_pack_reader.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters::preview_startup {

using preview_wire::WireModel;
enum class ProjectionStatus { Converted, InvalidBody, CannotRepresent, CapacityExceeded };

[[nodiscard]] inline bool ValidateRequestNetworkSettings(std::string_view body, WireModel model) {
  if (body.size() != 4) return false;
  std::uint32_t version = 0;
  for (const unsigned char byte : body) version = (version << 8) | byte;
  return version == static_cast<std::uint32_t>(model);
}

[[nodiscard]] inline ProjectionStatus ProjectNetworkSettings(
    std::string_view body, WireModel source, WireModel target, std::string& output) {
  constexpr std::size_t common_size = 10;
  detail::PacketCursor cursor(body);
  cursor.skip(2);
  const auto compression = cursor.little16();
  cursor.boolean();
  cursor.skip(5);
  const auto recovery = source == WireModel::P2259 ? cursor.byte() : 0;
  if (!cursor.finished() || (compression > 1 && compression != 65535) || recovery > 2)
    return ProjectionStatus::InvalidBody;
  // An active recovery policy needs a native transport contract on both ends.
  if (source != target && recovery != 0) return ProjectionStatus::CannotRepresent;

  std::string projected(body.substr(0, common_size));
  if (target == WireModel::P2259) projected.push_back(static_cast<char>(recovery));
  output.swap(projected);
  return ProjectionStatus::Converted;
}

[[nodiscard]] inline ProjectionStatus ProjectResourcePackStack(
    std::string_view body, WireModel source, WireModel target, std::string& output) {
  constexpr std::uint32_t metadata_pack_limit = 65535;
  if (body.size() > kResourcePackBodyBudget) return ProjectionStatus::CapacityExceeded;
  detail::ResourcePackCursor cursor(body);
  const auto packs = detail::ReadResourcePackStackPrefix(cursor);
  if (!packs) return ProjectionStatus::InvalidBody;
  const auto editor = cursor.fixed(1);
  if (!cursor.complete() || editor > (source == WireModel::P2259 ? 3U : 1U))
    return ProjectionStatus::InvalidBody;
  if (*packs > metadata_pack_limit) return ProjectionStatus::CapacityExceeded;
  // The old true flag does not identify a particular preview pack combination.
  if (source != target && editor != 0) return ProjectionStatus::CannotRepresent;

  output = std::string(body);
  return ProjectionStatus::Converted;
}

enum class StartGameReadStatus {
  Read,
  CapacityExceeded,
  InvalidSharedFields,
  InvalidManagedChat,
  InvalidTelemetry,
};

struct StartGameJoinLayout {
  bool has_join;
  std::size_t common_end;
  std::size_t telemetry_offset;
  std::optional<bool> managed_chat;
};

[[nodiscard]] inline StartGameReadStatus InspectStartGame(
    std::string_view body, WireModel model, StartGameJoinLayout& output) {
  if (body.size() > kStartGameBodyBudget) return StartGameReadStatus::CapacityExceeded;
  detail::StartGameCursor cursor(body);
  detail::StartGameSnapshot snapshot;
  if (!detail::Read2225StartGameThroughJoin(cursor, body, snapshot))
    return StartGameReadStatus::InvalidSharedFields;

  const auto common_end = cursor.offset();
  std::optional<bool> managed_chat;
  // The archive specifies the optional field. The preview model uses the
  // existing JoinInformation presence encoding until native bytes are available.
  if (model == WireModel::P2259 && snapshot.join && cursor.boolean())
    managed_chat = cursor.boolean();
  if (!cursor.valid()) return StartGameReadStatus::InvalidManagedChat;
  const auto telemetry_offset = cursor.offset();
  if (!detail::ReadCompleteStartGameTelemetry(cursor, snapshot) || snapshot.chat_restriction > 2)
    return StartGameReadStatus::InvalidTelemetry;
  output = {snapshot.join.has_value(), common_end, telemetry_offset, managed_chat};
  return StartGameReadStatus::Read;
}

[[nodiscard]] inline ProjectionStatus ProjectStartGame(
    std::string_view body, WireModel source, WireModel target, std::string& output) {
  StartGameJoinLayout layout;
  const auto status = InspectStartGame(body, source, layout);
  if (status == StartGameReadStatus::CapacityExceeded) return ProjectionStatus::CapacityExceeded;
  if (status != StartGameReadStatus::Read) return ProjectionStatus::InvalidBody;
  if (source == target || !layout.has_join) {
    output = std::string(body);
    return ProjectionStatus::Converted;
  }
  if (layout.managed_chat.value_or(false)) return ProjectionStatus::CannotRepresent;
  if (target == WireModel::P2259 && body.size() == kStartGameBodyBudget)
    return ProjectionStatus::CapacityExceeded;

  std::string projected(body.substr(0, layout.common_end));
  if (target == WireModel::P2259) projected.push_back('\0');
  projected.append(body.substr(layout.telemetry_offset));
  output.swap(projected);
  return ProjectionStatus::Converted;
}

} // namespace magicstar::packet_adapters::preview_startup
