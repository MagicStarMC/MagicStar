#ifndef MAGICSTAR_PACKET_ADAPTERS_P975_START_GAME_H_
#define MAGICSTAR_PACKET_ADAPTERS_P975_START_GAME_H_

#include <optional>
#include <string>
#include <utility>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P924/P924Wire.h"
#include "MagicStar/PacketAdapters/P2225/P2225StartGameReader.h"

namespace magicstar::packet_adapters {

using P975DefinitionSha256 = std::optional<std::string> (*)(std::string_view);

// The caller supplies metadata from an independently verified p975 registry.
struct P975StartGameTargetMetadata {
  std::uint64_t checksum;
  bool client_generation = false;
};

struct P975StartGameSourceMetadata {
  std::uint64_t checksum = 0;
  std::uint32_t block_properties = 0;
  bool hashes = false;
  bool client_generation = false;
  std::string base_game_version;
};

namespace detail {

enum class P975DefinitionPolicy { Preserve, OmitObservedSourceOnly };
enum class LegacyStartGameLayout { ThreeJoinOptionals, P924, P671, P685, P776, P786, P818, P121OptionalExperiments, P859, P898 };

struct P975StartGameSourceView {
  std::string_view body;
  std::string base_game_version;
  std::uint64_t checksum;
  std::uint32_t block_properties;
  bool hashes;
  bool client_generation;
  std::size_t block_properties_offset;
  std::size_t block_properties_size;
  std::size_t checksum_offset;
  std::size_t client_generation_offset;
  std::size_t telemetry_offset;
  std::uint8_t editor_migration;
};

struct P975StartGameReader : P2225StartGameSnapshotReader {
  std::size_t blockOffset = 0;
  std::size_t blockSize = 0;
  std::size_t checksumOffset = 0;
  std::size_t generationOffset = 0;

  bool BlockList(std::size_t begin, std::size_t end, std::uint32_t) {
    blockOffset = begin;
    blockSize = end - begin;
    return true;
  }

  bool Checksum(std::size_t begin, std::size_t) {
    checksumOffset = begin;
    return true;
  }

  bool GenerationAndLogging(std::size_t begin, const StartGameCursor&) {
    generationOffset = begin;
    return true;
  }
};

[[nodiscard]] inline StartGameConversionStatus ReadP975StartGameSource(
    std::string_view body, P975StartGameSourceView& output) {
  using Status = StartGameConversionStatus;
  if (body.size() > kStartGameBodyBudget) return Status::CapacityExceeded;
  StartGameSnapshot snapshot;
  StartGameCursor cursor(body);
  P975StartGameReader reader{{snapshot, body}};
  const auto status = Visit2225StartGameThroughJoin(cursor, reader);
  if (status != Status::Converted) return status;
  const auto telemetry_offset = cursor.offset();
  if (!VisitComplete2225StartGameTelemetry(cursor, reader) || snapshot.chat_restriction > 2)
    return Status::InvalidCanonicalBody;
  output = {body, std::move(snapshot.base_game_version), snapshot.checksum,
      static_cast<std::uint32_t>(snapshot.block_properties.size()), snapshot.hashes, snapshot.client_generation,
      reader.blockOffset, reader.blockSize, reader.checksumOffset, reader.generationOffset, telemetry_offset,
      snapshot.editor_migration};
  return Status::Converted;
}

[[nodiscard]] inline StartGameConversionStatus WriteP975StartGame(
    const P975StartGameSourceView& source,
    const P975StartGameTargetMetadata& target, std::string& output,
    P975DefinitionPolicy definitions = P975DefinitionPolicy::Preserve,
    LegacyStartGameLayout layout = LegacyStartGameLayout::ThreeJoinOptionals,
    std::string_view embedded_items = {}) {
  StartGameCursor cursor(source.body);
  const bool p121 = layout != LegacyStartGameLayout::ThreeJoinOptionals &&
      layout != LegacyStartGameLayout::P924;
  std::string converted;
  converted.reserve(source.body.size());
  std::size_t copied = 0;
  auto copy_through = [&](std::size_t end) {
    auto size = end - copied;
    if (size > kStartGameBodyBudget - converted.size()) return false;
    converted.append(source.body.substr(copied, size));
    copied = end;
    return true;
  };
  auto append_var = [&](std::uint32_t value) {
    std::string encoded;
    wire::appendVarUInt32(encoded, value);
    if (encoded.size() > kStartGameBodyBudget - converted.size()) return false;
    converted.append(encoded);
    return true;
  };
  cursor.var64();
  cursor.var64();
  cursor.vars(1);
  cursor.skip(30);
  cursor.string();
  cursor.vars(3);
  cursor.booleans(1);
  cursor.vars(2); // Difficulty and spawn X.
  if (layout == LegacyStartGameLayout::P924 || p121) {
    if (!copy_through(cursor.offset())) return StartGameConversionStatus::CapacityExceeded;
    const auto y = cursor.signed32();
    if (!append_var(std::bit_cast<std::uint32_t>(y))) return StartGameConversionStatus::CapacityExceeded;
    copied = cursor.offset();
  } else {
    cursor.vars(1);
  }
  cursor.vars(1); // Spawn Z.
  cursor.booleans(1);
  auto editor_world = cursor.signed32();
  auto created = cursor.boolean();
  auto exported = cursor.boolean();
  if (!copy_through(cursor.offset())) return StartGameConversionStatus::CapacityExceeded;
  cursor.skip(1); // Migration has no p975 representation.
  copied = cursor.offset();
  cursor.vars(1);
  auto education_offer = cursor.signed32();
  auto education = cursor.boolean();
  cursor.string();
  cursor.skip(8);
  cursor.booleans(3);
  cursor.vars(2);
  cursor.booleans(2);
  bool unsupported = editor_world != 0 || created || exported || education_offer != 0 || education;
  auto rules = cursor.var32();
  for (std::uint32_t index = 0; index < rules; ++index) {
    cursor.string();
    cursor.booleans(1);
    switch (cursor.var32()) {
      case 0: unsupported = true; break; // p975 has no unset gamerule value.
      case 1: cursor.booleans(1); break;
      case 2: {
        if (!copy_through(cursor.offset())) return StartGameConversionStatus::CapacityExceeded;
        auto value = cursor.little32();
        if (!append_var(value)) return StartGameConversionStatus::CapacityExceeded;
        copied = cursor.offset();
        break;
      }
      case 3: cursor.skip(4); break;
    }
  }
  auto experiments = cursor.little32();
  for (std::uint32_t index = 0; index < experiments; ++index) {
    cursor.string();
    cursor.booleans(1);
  }
  cursor.booleans(3);
  if (!copy_through(cursor.offset())) return StartGameConversionStatus::CapacityExceeded;
  auto permission = cursor.byte();
  if (permission > 3) return StartGameConversionStatus::InvalidCanonicalBody;
  if (!append_var(static_cast<std::uint32_t>(permission) << 1))
    return StartGameConversionStatus::CapacityExceeded;
  copied = cursor.offset();
  cursor.skip(4);
  cursor.booleans(10);
  cursor.string();
  cursor.skip(8);
  cursor.booleans(1);
  cursor.string();
  cursor.string();
  const auto force_experiments_offset = cursor.offset();
  const bool has_force_experiments = cursor.boolean();
  const bool force_experiments = has_force_experiments && cursor.boolean();
  if (p121) unsupported = unsupported || source.editor_migration != 0;
  if (layout == LegacyStartGameLayout::P859 || layout == LegacyStartGameLayout::P898) {
    if (!copy_through(force_experiments_offset) || converted.size() == kStartGameBodyBudget)
      return StartGameConversionStatus::CapacityExceeded;
    converted.push_back(static_cast<char>(force_experiments));
    copied = cursor.offset();
  }
  cursor.skip(2);
  if (!copy_through(cursor.offset())) return StartGameConversionStatus::CapacityExceeded;
  auto editor_policy = cursor.signed32();
  auto anonymous_drops = cursor.boolean();
  unsupported = unsupported || editor_policy != 0 || anonymous_drops;
  copied = cursor.offset();
  if (p121) {
    const bool p671 = layout == LegacyStartGameLayout::P671;
    StartGameCursor ids(source.body.substr(source.telemetry_offset));
    const auto encoded_id = [&] {
      const auto begin = ids.offset();
      ids.string();
      return source.body.substr(source.telemetry_offset + begin, ids.offset() - begin);
    };
    const auto server = encoded_id();
    const auto scenario = encoded_id();
    const auto world = encoded_id();
    const auto owner = encoded_id();
    // The reader validated the full tail. Older worlds place these strings
    // before LevelId and send WorldId before ScenarioId.
    if (!p671) {
      for (auto id : {server, world, scenario}) {
        if (id.size() > kStartGameBodyBudget - converted.size())
          return StartGameConversionStatus::CapacityExceeded;
        converted.append(id);
      }
    }
    if (p671 || layout == LegacyStartGameLayout::P685 ||
        layout == LegacyStartGameLayout::P776 || layout == LegacyStartGameLayout::P786) {
      cursor.string(); // Level ID
      cursor.string(); // Display name
      cursor.string(); // Template identity
      cursor.boolean(); // Trial
      // 776 splits the item registry out of StartGame, but rewind starts at 786.
      const auto movement = layout == LegacyStartGameLayout::P685 || layout == LegacyStartGameLayout::P776 ? 1U : 2U;
      if (!copy_through(cursor.offset()) || !append_var(movement << 1))
        return StartGameConversionStatus::CapacityExceeded;
    } else {
      if (owner.size() > kStartGameBodyBudget - converted.size())
        return StartGameConversionStatus::CapacityExceeded;
      converted.append(owner);
    }
  }
  const auto after_block_properties = source.block_properties_offset + source.block_properties_size;
  if (definitions == P975DefinitionPolicy::OmitObservedSourceOnly) {
    if (!copy_through(source.block_properties_offset))
      return StartGameConversionStatus::CapacityExceeded;
    if (!append_var(0)) return StartGameConversionStatus::CapacityExceeded;
    copied = after_block_properties;
  }
  if (layout == LegacyStartGameLayout::P671 || layout == LegacyStartGameLayout::P685) {
    if (embedded_items.empty()) return StartGameConversionStatus::UnsupportedWorld;
    if (!copy_through(after_block_properties) || embedded_items.size() > kStartGameBodyBudget - converted.size())
      return StartGameConversionStatus::CapacityExceeded;
    converted.append(embedded_items);
  }
  // The validated source offsets avoid reinterpreting its newer optional joins.
  if (!copy_through(source.checksum_offset)) return StartGameConversionStatus::CapacityExceeded;
  if (converted.size() > kStartGameBodyBudget - 8) return StartGameConversionStatus::CapacityExceeded;
  for (unsigned shift = 0; shift < 64; shift += 8)
    converted.push_back(static_cast<char>(target.checksum >> shift));
  copied = source.checksum_offset + 8;
  if (!copy_through(source.client_generation_offset)) return StartGameConversionStatus::CapacityExceeded;
  if (converted.size() == kStartGameBodyBudget) return StartGameConversionStatus::CapacityExceeded;
  converted.push_back(static_cast<char>(target.client_generation));
  copied = source.client_generation_offset + 1;
  if (layout == LegacyStartGameLayout::P121OptionalExperiments || layout == LegacyStartGameLayout::P859) {
    if (!copy_through(source.client_generation_offset + 2) || converted.size() == kStartGameBodyBudget)
      return StartGameConversionStatus::CapacityExceeded;
    converted.push_back('\0'); // The removed experimental death-system flag defaults to disabled.
  }
  const auto join_offset = source.client_generation_offset + 3;
  StartGameCursor join(source.body.substr(join_offset));
  if (join.boolean()) {
    // Gathering changed fixed UUID/string members into optional members. Presence
    // lost the two p975 names. Refuse either rather than fabricate missing data.
    if (join.boolean()) unsupported = true;
    else {
      if (join.boolean()) {
        if (layout == LegacyStartGameLayout::P924 || p121) unsupported = true;
        join.string(); join.string();
      }
      if (join.boolean()) unsupported = true;
    }
    if (layout == LegacyStartGameLayout::P924 && !unsupported) {
      if (!copy_through(join_offset + 1) || converted.size() == kStartGameBodyBudget)
        return StartGameConversionStatus::CapacityExceeded;
      converted.push_back('\0'); // 924 writes one absent inner field.
      copied = join_offset + join.offset();
    }
  }
  if (unsupported) return StartGameConversionStatus::UnsupportedWorld;
  if (!copy_through(p121 ? join_offset : source.body.size())) return StartGameConversionStatus::CapacityExceeded;
  output.swap(converted);
  return StartGameConversionStatus::Converted;
}

} // namespace detail

[[nodiscard]] inline StartGameConversionStatus ConvertP2225StartGameToP975(
    std::string_view body, std::string& output,
    const P975StartGameTargetMetadata& target) {
  detail::P975StartGameSourceView source{};
  auto status = detail::ReadP975StartGameSource(body, source);
  if (status != StartGameConversionStatus::Converted) return status;
  return detail::WriteP975StartGame(source, target, output);
}

[[nodiscard]] inline StartGameConversionStatus ConvertP2225StartGameToP975Vanilla(
    std::string_view body, std::string& output,
    P975StartGameSourceMetadata& source_metadata,
    const P975StartGameTargetMetadata& target,
    P975DefinitionSha256 sha256 = nullptr,
    detail::LegacyStartGameLayout layout = detail::LegacyStartGameLayout::ThreeJoinOptionals,
    std::string_view embedded_items = {}) {
  detail::P975StartGameSourceView source{};
  auto status = detail::ReadP975StartGameSource(body, source);
  if (status != StartGameConversionStatus::Converted) return status;
  if (source.base_game_version != "*")
    return StartGameConversionStatus::UnsupportedWorld;
  if (!source.hashes) return StartGameConversionStatus::UnsupportedPalette;
  auto definitions = detail::P975DefinitionPolicy::Preserve;
  if (source.block_properties != 0) {
    // All 98 names in this exact observed source profile are absent from the
    // pinned public 1.26.20 palette (1417 source states). Its terrain projects
    // separately; altered, custom or reordered definitions remain unsupported.
    if (source.block_properties != 98 || source.block_properties_size != 72860 ||
        !sha256) return StartGameConversionStatus::UnsupportedWorld;
    const auto digest = sha256(body.substr(source.block_properties_offset,
                                           source.block_properties_size));
    if (!digest || *digest !=
        "1e7e585257e8f57e4bf29f8c84f8b43683b007772ace91355302f0a22897d247")
      return StartGameConversionStatus::UnsupportedWorld;
    definitions = detail::P975DefinitionPolicy::OmitObservedSourceOnly;
  }
  P975StartGameSourceMetadata metadata{source.checksum, source.block_properties,
      source.hashes, source.client_generation, std::string(source.base_game_version)};
  status = detail::WriteP975StartGame(source, target, output, definitions, layout, embedded_items);
  if (status == StartGameConversionStatus::Converted) source_metadata = std::move(metadata);
  return status;
}

} // namespace magicstar::packet_adapters

#endif // MAGICSTAR_PACKET_ADAPTERS_P975_START_GAME_H_
