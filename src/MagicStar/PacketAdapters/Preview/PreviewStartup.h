#pragma once

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/Preview/PreviewWireModel.h"
#include "MagicStar/PacketAdapters/P2225/P2225StartGameReader.h"
#include "MagicStar/PacketAdapters/Common/ResourcePackReader.h"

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

namespace start_game {

// These are the three encoded fields of StartGameTargetWorld. The fixed
// reference owns the definition order and the exact network NBT for each row.
struct WorldLayout {
  std::size_t definitions_begin{}, definitions_end{}, checksum{}, client_generation{};
  std::uint8_t editor_migration{};
  bool hashes{};
};

struct LayoutReader : detail::P2225StartGameSnapshotReader {
  WorldLayout world{};

  // Locating wire boundaries does not require materializing repeated rows.
  static void Rule(std::string_view, bool, decltype(detail::StartGameRule::value)) {}
  static void Experiment(std::string_view, bool) {}
  static bool BlockDefinition(detail::StartGameCursor& cursor, std::string_view) {
    return detail::ReadNetworkNbtCompound(cursor);
  }
  static bool PlayerProperties(detail::StartGameCursor& cursor) {
    return detail::ReadNetworkNbtCompound(cursor);
  }
  bool BlockList(std::size_t begin, std::size_t end, std::uint32_t) {
    world.definitions_begin = begin;
    world.definitions_end = end;
    return true;
  }
  bool Checksum(std::size_t begin, std::size_t) {
    world.checksum = begin;
    return true;
  }
  bool GenerationAndLogging(std::size_t begin, const detail::StartGameCursor&) {
    world.client_generation = begin;
    return true;
  }
};

[[nodiscard]] inline StartGameReadStatus ReadLayout(
    std::string_view body, WireModel model, StartGameJoinLayout& join, WorldLayout& world) {
  if (body.size() > kStartGameBodyBudget) return StartGameReadStatus::CapacityExceeded;
  detail::StartGameCursor cursor(body);
  detail::StartGameSnapshot snapshot;
  LayoutReader reader{{snapshot, body}};
  if (detail::Visit2225StartGameThroughJoin(cursor, reader) != StartGameConversionStatus::Converted)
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
  join = {snapshot.join.has_value(), common_end, telemetry_offset, managed_chat};
  world = reader.world;
  world.hashes = snapshot.hashes;
  world.editor_migration = snapshot.editor_migration;
  return StartGameReadStatus::Read;
}

} // namespace start_game

[[nodiscard]] inline StartGameReadStatus InspectStartGame(
    std::string_view body, WireModel model, StartGameJoinLayout& output) {
  start_game::WorldLayout world;
  return start_game::ReadLayout(body, model, output, world);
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

enum class StartGameWorldProjectionStatus {
  Converted, InvalidPreviewBody, Invalid2225Reference, ManagedChatEnabled,
  IncompatibleBlockIdMode, CapacityExceeded,
};

// The caller must supply a StartGame captured from the intended 2225 world.
// Its registry cannot be inferred from a preview body or from a protocol ID.
[[nodiscard]] inline StartGameWorldProjectionStatus ProjectPreviewStartGameTo2225World(
    std::string_view preview, std::string_view reference2225, std::string& output) {
  using Status = StartGameWorldProjectionStatus;
  if (preview.size() > kStartGameBodyBudget || reference2225.size() > kStartGameBodyBudget)
    return Status::CapacityExceeded;

  StartGameJoinLayout join, reference_join;
  start_game::WorldLayout source, target;
  if (start_game::ReadLayout(preview, WireModel::P2259, join, source) != StartGameReadStatus::Read ||
      source.editor_migration > 1)
    return Status::InvalidPreviewBody;
  if (start_game::ReadLayout(reference2225, WireModel::P2225, reference_join, target) !=
          StartGameReadStatus::Read || target.editor_migration > 1)
    return Status::Invalid2225Reference;
  if (join.managed_chat.value_or(false)) return Status::ManagedChatEnabled;
  // Replacing definitions cannot translate between sequential IDs and hashes.
  if (source.hashes != target.hashes) return Status::IncompatibleBlockIdMode;

  const auto definitions = reference2225.substr(target.definitions_begin,
                                                 target.definitions_end - target.definitions_begin);
  const auto retained = preview.size() - (source.definitions_end - source.definitions_begin) -
                        (join.telemetry_offset - join.common_end);
  if (definitions.size() > kStartGameBodyBudget - retained) return Status::CapacityExceeded;

  std::string projected;
  projected.reserve(retained + definitions.size());
  projected.append(preview.substr(0, source.definitions_begin));
  projected.append(definitions);
  projected.append(preview.substr(source.definitions_end, source.checksum - source.definitions_end));
  projected.append(reference2225.substr(target.checksum, sizeof(std::uint64_t)));
  const auto template_begin = source.checksum + sizeof(std::uint64_t);
  projected.append(preview.substr(template_begin, source.client_generation - template_begin));
  projected.push_back(reference2225[target.client_generation]);
  const auto after_generation = source.client_generation + 1;
  projected.append(preview.substr(after_generation, join.common_end - after_generation));
  projected.append(preview.substr(join.telemetry_offset));
  output.swap(projected);
  return Status::Converted;
}

} // namespace magicstar::packet_adapters::preview_startup
