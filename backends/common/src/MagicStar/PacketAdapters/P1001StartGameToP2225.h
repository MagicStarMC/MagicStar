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

inline constexpr std::uint64_t kP1001TargetStartGameChecksum = 0x449b4d8291a8c9a2ULL;
inline constexpr std::size_t kP1001TargetDefinitionBytes = 72860;
inline constexpr std::string_view kP1001TargetDefinitionSha256 =
    "1e7e585257e8f57e4bf29f8c84f8b43683b007772ace91355302f0a22897d247";

class P1001ReferenceStartGameProjection : public P2225StartGameSnapshotReader {
 public:
  static constexpr bool allows_nil_rule = false;

  P1001ReferenceStartGameProjection(StartGameSnapshot& fields, std::string_view source,
                                   std::string_view definitions)
      : P2225StartGameSnapshotReader{fields, source}, definitions_(definitions) {
    projected_.reserve(std::min(kStartGameBodyBudget, source.size() + definitions.size()));
  }

  static void Rule(std::string_view, bool, const decltype(StartGameRule::value)&) {}
  static void Experiment(std::string_view, bool) {}
  static bool BlockDefinition(StartGameCursor& cursor, std::string_view) {
    return ReadNetworkNbtCompound(cursor);
  }
  static bool PlayerProperties(StartGameCursor& cursor) { return ReadNetworkNbtCompound(cursor); }

  void JoinInformation(StartGameCursor& cursor) {
    if (!cursor.boolean()) return;
    // Check full legacy framing before reporting that populated children are unsupported.
    if (cursor.boolean()) {
      unsupported_world_ = true;
      cursor.skip(16);
      cursor.string();
      cursor.skip(16);
      cursor.string();
      cursor.string();
      cursor.skip(16);
      cursor.string();
      cursor.string();
    }
    if (cursor.boolean()) {
      unsupported_world_ = true;
      cursor.string();
      cursor.string();
    }
    if (cursor.boolean()) {
      unsupported_world_ = true;
      if (cursor.boolean()) cursor.string();
      if (cursor.boolean()) cursor.string();
      cursor.string();
    }
  }

  bool Migration(std::size_t begin, std::size_t end) {
    return ReplaceLittle(begin, end, std::uint8_t{0});
  }

  bool IntegerRule(std::size_t begin, std::size_t end, std::uint32_t bits) {
    return ReplaceLittle(begin, end, bits);
  }

  bool Permission(std::size_t begin, std::size_t end, std::uint8_t value) {
    return ReplaceLittle(begin, end, value);
  }

  bool BlockList(std::size_t begin, std::size_t end, std::uint32_t count) {
    source_definitions_ = count;
    return Replace(begin, end, definitions_);
  }

  bool Checksum(std::size_t begin, std::size_t end) {
    return ReplaceLittle(begin, end, kP1001TargetStartGameChecksum);
  }

  bool LegacyLogging(std::size_t begin, std::size_t end, bool logging) {
    unsupported_world_ = logging;
    return Replace(begin, end, {});
  }

  [[nodiscard]] StartGameConversionStatus Finish(
      StartGameCursor& cursor, std::uint64_t source_checksum, std::string& output) {
    using Status = StartGameConversionStatus;
    if (!VisitComplete2225StartGameTelemetry(cursor, *this) || snapshot.chat_restriction > 2)
      return Status::InvalidCanonicalBody;
    if (!source_checksum || snapshot.checksum != source_checksum || source_definitions_ != 0 ||
        !snapshot.hashes)
      return Status::UnsupportedPalette;
    if (unsupported_world_ || snapshot.base_game_version != "*" || snapshot.client_generation ||
        !snapshot.server_authoritative_inventory || snapshot.editor_world_type != 0 ||
        snapshot.created_in_editor || snapshot.exported_from_editor ||
        snapshot.education_offer != 0 || snapshot.education_features_enabled)
      return Status::UnsupportedWorld;
    if (!Replace(body.size(), body.size(), {})) return Status::CapacityExceeded;
    output.swap(projected_);
    return Status::Converted;
  }

 private:
  bool Replace(std::size_t begin, std::size_t end, std::string_view replacement) {
    const auto unchanged = begin - copied_;
    const auto available = kStartGameBodyBudget - projected_.size();
    if (unchanged > available || replacement.size() > available - unchanged) return false;
    projected_.append(body.substr(copied_, unchanged));
    projected_.append(replacement);
    copied_ = end;
    return true;
  }

  template <class UInt>
  bool ReplaceLittle(std::size_t begin, std::size_t end, UInt value) {
    std::array<char, sizeof(UInt)> bytes{};
    for (std::size_t index = 0; index < bytes.size(); ++index)
      bytes[index] = static_cast<char>(static_cast<std::uint8_t>(value >> (8 * index)));
    return Replace(begin, end, std::string_view(bytes.data(), bytes.size()));
  }

  std::string_view definitions_;
  std::string projected_;
  std::size_t copied_ = 0;
  std::uint32_t source_definitions_ = 0;
  bool unsupported_world_ = false;
};

[[nodiscard]] inline StartGameConversionStatus ProjectP1001ReferenceStartGame(
    std::string_view body, std::uint64_t source_checksum, std::string_view verified_definitions,
    std::string& output) {
  if (body.size() > kStartGameBodyBudget) return StartGameConversionStatus::CapacityExceeded;
  StartGameCursor cursor(body);
  StartGameSnapshot snapshot;
  P1001ReferenceStartGameProjection projection(snapshot, body, verified_definitions);
  const auto status = VisitStartGameThroughJoin<StartGameSourceLayout::P1001Reference>(cursor, projection);
  if (status != StartGameConversionStatus::Converted) return status;
  return projection.Finish(cursor, source_checksum, output);
}

}  // namespace detail

// The pinned public 1001 codec uses unsigned VarInt rule bits. Native 26.32.2
// requires its own wire confirmation before a session can call this entry.
[[nodiscard]] inline StartGameConversionStatus ConvertP1001ReferenceStartGameToP2225(
    std::string_view body, std::uint64_t source_checksum, std::string_view native_2225_definitions,
    std::string& output) {
  using Status = StartGameConversionStatus;
  if (body.size() > kStartGameBodyBudget) return Status::CapacityExceeded;
  if (native_2225_definitions.size() != detail::kP1001TargetDefinitionBytes)
    return Status::UnsupportedPalette;
  const auto bytes = std::span(reinterpret_cast<const std::uint8_t*>(native_2225_definitions.data()),
                               native_2225_definitions.size());
  if (sha256Hex(bytes) != detail::kP1001TargetDefinitionSha256) return Status::UnsupportedPalette;
  return detail::ProjectP1001ReferenceStartGame(body, source_checksum, native_2225_definitions, output);
}

}  // namespace magicstar::packet_adapters
