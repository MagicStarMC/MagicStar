#ifndef MAGICSTAR_PACKET_ADAPTERS_P944_INITIAL_WORLD_H_
#define MAGICSTAR_PACKET_ADAPTERS_P944_INITIAL_WORLD_H_

#include <bit>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P975/P975StartGame.h"

namespace magicstar::packet_adapters {

// Observed on the signed BDS 1.26.10.4 vanilla runtime, not inferred from the
// palette's hash or borrowed from another target version.
inline constexpr std::uint64_t kP944BlockStateChecksum = 12362825084937591915ULL;

// Observed in the StartGame of the signed vanilla BDS 1.26.0.2 image.
inline constexpr std::uint64_t kVerifiedP924BlockStateChecksum = 8540414686134888609ULL;

[[nodiscard]] inline StartGameConversionStatus ConvertP2225VanillaStartGameToP924(
    std::string_view body, std::string& output, P975StartGameSourceMetadata& metadata,
    P975DefinitionSha256 sha256 = nullptr) {
  detail::StartGameSnapshot source;
  const auto status = detail::Decode2225StartGame(body, source);
  if (status != StartGameConversionStatus::Converted) return status;
  if (source.editor_migration != 0) return StartGameConversionStatus::UnsupportedWorld;
  return ConvertP2225StartGameToP975Vanilla(body, output, metadata, {kVerifiedP924BlockStateChecksum, false}, sha256,
                                          detail::LegacyStartGameLayout::P924);
}

// The connection must also establish its native source registry identity and
// publish its own item binding. This function only selects vanilla world data.
[[nodiscard]] inline StartGameConversionStatus ConvertP2225VanillaStartGameToP944(
    std::string_view body, std::string& output, P975StartGameSourceMetadata& metadata,
    P975DefinitionSha256 sha256 = nullptr) {
  using Status = StartGameConversionStatus;
  detail::StartGameSnapshot source;
  const auto status = detail::Decode2225StartGame(body, source);
  if (status != Status::Converted) return status;
  if (source.editor_migration != 0) return Status::UnsupportedWorld;
  // The vanilla 944 and 975 envelopes agree with education disabled and no
  // gathering/presence fields. The target checksum comes from the 944 capture.
  return ConvertP2225StartGameToP975Vanilla(body, output, metadata,
                                           {kP944BlockStateChecksum, false}, sha256);
}

enum class P944DimensionStatus { Converted, Malformed, Unsupported, TooLarge };

[[nodiscard]] inline P944DimensionStatus ConvertP2225DimensionDataToP944(
    std::string_view body, std::string& output) {
  using Status = P944DimensionStatus;
  constexpr std::size_t kBudget = 1024U * 1024U;
  if (body.size() > kBudget) return Status::TooLarge;
  detail::StartGameCursor cursor(body);
  const auto count = cursor.var32();
  if (!cursor.valid() || count > 256 || cursor.count(count, 24) != count) {
    return Status::Malformed;
  }
  std::string converted(body.substr(0, cursor.offset()));
  auto append_signed = [&converted](std::int32_t value) {
    const auto bits = std::bit_cast<std::uint32_t>(value);
    wire::appendVarUInt32(converted, (bits << 1) ^ (0U - (bits >> 31)));
  };
  bool unsupported = false;
  for (std::uint32_t index = 0; index < count && cursor.valid(); ++index) {
    const auto name_begin = cursor.offset();
    cursor.string();
    const auto name_end = cursor.offset();
    const auto minimum = cursor.signed32();
    const auto height = cursor.signed32();
    const auto generator = cursor.signed32();
    const auto type = cursor.signed32();
    bool has_pack = false;
    for (unsigned byte = 0; byte < 16; ++byte) has_pack |= cursor.byte() != 0;
    const auto biome_size = cursor.var32();
    cursor.skip(biome_size);
    const auto cloud_height = cursor.signed32();
    const auto clouds = cursor.boolean();
    const auto maximum = static_cast<std::int64_t>(minimum) + height;
    if (height <= 0 || maximum > std::numeric_limits<std::int32_t>::max() ||
        maximum < std::numeric_limits<std::int32_t>::min() || type != 0 ||
        has_pack || biome_size != 0 || cloud_height != 0 || clouds) {
      unsupported = true;
      continue;
    }
    if (!cursor.valid()) return Status::Malformed;
    converted.append(body.substr(name_begin, name_end - name_begin));
    append_signed(static_cast<std::int32_t>(maximum));
    append_signed(minimum);
    append_signed(generator);
  }
  if (!cursor.finished()) return Status::Malformed;
  if (unsupported) return Status::Unsupported;
  if (converted.size() > kBudget) return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P944_INITIAL_WORLD_H_
