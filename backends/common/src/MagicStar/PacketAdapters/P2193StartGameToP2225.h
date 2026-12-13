#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/FixtureEnvelope.h"
#include "MagicStar/PacketAdapters/P2225StartGameReader.h"

namespace magicstar::packet_adapters {

namespace detail {

inline constexpr std::string_view kP2193StartGameDefinitionSha256 =
    "a790bc7598bbce6809fd2e5cf6959d1b25bf9013d28227a284ba553ab62b8726";

struct P2193StartGameWireReader : P2225StartGameSnapshotReader {
  struct Definition {
    std::string_view name;
    std::string_view network_nbt;
  };

  std::size_t migration_offset{};
  std::size_t checksum_offset{};
  std::size_t definition_count{};
  std::size_t definition_bytes{};
  std::array<Definition, kVanillaStartGameDefinitionCount> definitions{};

  static void Rule(std::string_view, bool, const decltype(StartGameRule::value)&) {}
  static void Experiment(std::string_view, bool) {}
  bool BlockDefinition(StartGameCursor& cursor, std::string_view name) {
    const auto begin = cursor.offset();
    if (!ReadNetworkNbtCompound(cursor)) return false;
    if (definition_count < definitions.size())
      definitions[definition_count] = {name, body.substr(begin, cursor.offset() - begin)};
    ++definition_count;
    return true;
  }
  static bool PlayerProperties(StartGameCursor& cursor) {
    return ReadNetworkNbtCompound(cursor);
  }

  bool Migration(std::size_t begin, std::size_t) {
    migration_offset = begin;
    return true;
  }
  bool BlockList(std::size_t begin, std::size_t end, std::uint32_t) {
    definition_bytes = end - begin;
    return true;
  }
  bool Checksum(std::size_t begin, std::size_t) {
    checksum_offset = begin;
    return true;
  }
};

[[nodiscard]] inline StartGameConversionStatus Project2193StartGameTo2225(
    std::string_view body, std::string& output, std::string_view definition_sha256) {
  using Status = StartGameConversionStatus;
  // The target always grows by one byte.
  if (body.size() >= kStartGameBodyBudget) return Status::CapacityExceeded;

  StartGameCursor cursor(body);
  StartGameSnapshot snapshot;
  P2193StartGameWireReader reader{{snapshot, body}};
  if (VisitStartGameThroughJoin<StartGameWireLayout::P2193>(cursor, reader) != Status::Converted ||
      !VisitComplete2225StartGameTelemetry(cursor, reader) || snapshot.chat_restriction > 2)
    return Status::InvalidCanonicalBody;

  if (snapshot.checksum != 0xe21c8f23f7ac6cd2ULL || snapshot.base_game_version != "*" ||
      snapshot.editor_world_type != 0 || !snapshot.hashes || snapshot.client_generation ||
      reader.definition_count != kVanillaStartGameDefinitionCount ||
      reader.definition_bytes != kVanillaStartGameDefinitionBytes)
    return Status::UnsupportedWorld;

  // Native registries can enumerate the same rows in different orders.
  // Check their exact NBT bytes in name order and preserve source order on the wire.
  std::ranges::sort(reader.definitions, {}, &P2193StartGameWireReader::Definition::name);
  StartGameWriter ordered;
  ordered.bytes.reserve(reader.definition_bytes);
  ordered.varUInt32(static_cast<std::uint32_t>(reader.definition_count));
  for (const auto& definition : reader.definitions) {
    ordered.string(definition.name);
    ordered.bytes.append(definition.network_nbt);
  }
  const auto definition_bytes = std::span(
      reinterpret_cast<const std::uint8_t*>(ordered.bytes.data()), ordered.bytes.size());
  if (sha256Hex(definition_bytes) != definition_sha256) return Status::UnsupportedWorld;

  StartGameWriter target;
  target.bytes.reserve(body.size() + 1);
  target.bytes.append(body.substr(0, reader.migration_offset));
  target.byte(0);  // Legacy editor migration is the vanilla configuration supported here.
  target.bytes.append(body.substr(reader.migration_offset,
                                  reader.checksum_offset - reader.migration_offset));
  target.little64(0x449b4d8291a8c9a2ULL);
  target.bytes.append(body.substr(reader.checksum_offset + sizeof(std::uint64_t)));
  output.swap(target.bytes);
  return Status::Converted;
}

}  // namespace detail

// Projects a native 2193 StartGame body for the verified vanilla 2225 registry.
[[nodiscard]] inline StartGameConversionStatus ConvertP2193StartGameToP2225(
    std::string_view body, std::string& output) {
  return detail::Project2193StartGameTo2225(body, output, detail::kP2193StartGameDefinitionSha256);
}

}  // namespace magicstar::packet_adapters
