#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/FixtureEnvelope.h"
#include "MagicStar/PacketAdapters/P2225StartGameReader.h"

namespace magicstar::packet_adapters {

namespace detail {

inline constexpr std::size_t kP2168TargetDefinitionCount = 98;
inline constexpr std::size_t kP2168TargetDefinitionBytes = 72860;
inline constexpr std::string_view kP2168TargetDefinitionSha256 =
    "1e7e585257e8f57e4bf29f8c84f8b43683b007772ace91355302f0a22897d247";
inline constexpr std::uint64_t kP2168StartGameChecksum = 0x28301e81e1209643ULL;
inline constexpr std::uint64_t kP2168TargetStartGameChecksum = 0x449b4d8291a8c9a2ULL;

struct P2168StartGameWireReader : P2225StartGameSnapshotReader {
  struct PresenceNames {
    std::size_t begin;
    std::size_t end;
    bool has_nonempty_name;
  };

  std::size_t migration{};
  std::size_t definitions_begin{};
  std::size_t definitions_end{};
  std::uint32_t definition_count{};
  std::size_t checksum{};
  std::optional<PresenceNames> presence_names{};

  static void Rule(std::string_view, bool, const decltype(StartGameRule::value)&) {}
  static void Experiment(std::string_view, bool) {}
  static bool BlockDefinition(StartGameCursor& cursor, std::string_view) {
    return ReadNetworkNbtCompound(cursor);
  }
  static bool PlayerProperties(StartGameCursor& cursor) {
    return ReadNetworkNbtCompound(cursor);
  }

  void JoinInformation(StartGameCursor& cursor) {
    if (!cursor.boolean()) return;
    ReadStartGameGatheringAndStore(cursor, snapshot.join.emplace());
    if (!cursor.boolean()) return;
    const auto names_begin = cursor.offset();
    const auto experience_name = cursor.boolean() ? cursor.readString() : std::string_view{};
    const auto world_name = cursor.boolean() ? cursor.readString() : std::string_view{};
    presence_names = {names_begin, cursor.offset(), !experience_name.empty() || !world_name.empty()};
    (void)cursor.readString();  // 2168 requires a rich ID when presence exists.
  }

  bool Migration(std::size_t begin, std::size_t) {
    migration = begin;
    return true;
  }
  bool BlockList(std::size_t begin, std::size_t end, std::uint32_t count) {
    definitions_begin = begin;
    definitions_end = end;
    definition_count = count;
    return true;
  }
  bool Checksum(std::size_t begin, std::size_t) {
    checksum = begin;
    return true;
  }
};

[[nodiscard]] inline bool ValidateP2168TargetDefinitions(
    std::string_view definitions, std::string_view expected_sha256) {
  if (definitions.size() != kP2168TargetDefinitionBytes) return false;
  StartGameCursor cursor(definitions);
  if (cursor.var32() != kP2168TargetDefinitionCount) return false;
  for (std::size_t index = 0; index < kP2168TargetDefinitionCount; ++index) {
    if (cursor.readString().empty() || !ReadNetworkNbtCompound(cursor)) return false;
  }
  if (!cursor.finished()) return false;
  const auto bytes = std::span(reinterpret_cast<const std::uint8_t*>(definitions.data()),
                               definitions.size());
  return sha256Hex(bytes) == expected_sha256;
}

[[nodiscard]] inline StartGameConversionStatus Project2168StartGameTo2225(
    std::string_view body, std::string_view target_definitions, std::string& output,
    std::string_view expected_definition_sha256) {
  using Status = StartGameConversionStatus;
  if (body.size() > kStartGameBodyBudget) return Status::CapacityExceeded;

  StartGameCursor cursor(body);
  StartGameSnapshot snapshot;
  P2168StartGameWireReader reader{{snapshot, body}};
  if (VisitStartGameThroughJoin<StartGameWireLayout::P2168>(cursor, reader) != Status::Converted ||
      !VisitComplete2225StartGameTelemetry(cursor, reader) || snapshot.chat_restriction > 2) {
    return Status::InvalidCanonicalBody;
  }
  if (snapshot.checksum != kP2168StartGameChecksum || snapshot.base_game_version != "*" ||
      snapshot.editor_world_type != 0 || !snapshot.hashes || snapshot.client_generation ||
      reader.definition_count != 0 ||
      (reader.presence_names && reader.presence_names->has_nonempty_name)) {
    return Status::UnsupportedWorld;
  }
  if (!ValidateP2168TargetDefinitions(target_definitions, expected_definition_sha256)) {
    return Status::UnsupportedPalette;
  }

  const auto& names = reader.presence_names;
  const auto removed_names_bytes = names ? names->end - names->begin - 1 : 0;
  // The zero-definition count is one byte, replaced by the new migration byte.
  const auto target_size = body.size() + target_definitions.size() - removed_names_bytes;
  if (target_size > kStartGameBodyBudget) return Status::CapacityExceeded;

  StartGameWriter target;
  target.bytes.reserve(target_size);
  target.bytes.append(body.substr(0, reader.migration));
  target.byte(0);  // The observed 2225 vanilla profile uses no editor migration.
  target.bytes.append(body.substr(reader.migration, reader.definitions_begin - reader.migration));
  target.bytes.append(target_definitions);
  target.bytes.append(body.substr(reader.definitions_end, reader.checksum - reader.definitions_end));
  target.little64(kP2168TargetStartGameChecksum);
  const auto after_checksum = reader.checksum + sizeof(std::uint64_t);
  if (names) {
    target.bytes.append(body.substr(after_checksum, names->begin - after_checksum));
    target.boolean(true);  // The 2168 rich ID becomes a present 2225 optional string.
    target.bytes.append(body.substr(names->end));
  } else {
    target.bytes.append(body.substr(after_checksum));
  }
  output.swap(target.bytes);
  return Status::Converted;
}

}  // namespace detail

// Accepts the native 2168 body and the complete pinned 2225 block-definition section.
// Both arguments are borrowed until success, so either may alias output.
[[nodiscard]] inline StartGameConversionStatus ConvertP2168StartGameToP2225(
    std::string_view body, std::string_view target_definitions, std::string& output) {
  return detail::Project2168StartGameTo2225(body, target_definitions, output,
                                           detail::kP2168TargetDefinitionSha256);
}

}  // namespace magicstar::packet_adapters
