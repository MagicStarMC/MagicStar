#ifndef MAGICSTAR_PACKET_ADAPTERS_P2193_ACTOR_CATALOG_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2193_ACTOR_CATALOG_H_

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"
#include "MagicStar/PacketAdapters/P2193/P2193Actor.h"

namespace magicstar::packet_adapters {
namespace detail {

// Rank in kP2193ActorTypes for each row of the native 2193 directory.
inline constexpr std::array<std::uint8_t, kP2193ActorTypes.size()> kP2193ActorCatalogOrder{
    84, 117, 116, 5, 108, 121, 14, 59, 41, 66, 64, 97, 126, 125, 38, 102, 45, 33, 100, 31,
    92, 128, 132, 95, 70, 30, 57, 77, 12, 124, 104, 94, 23, 20, 110, 56, 68, 40, 18, 93,
    58, 135, 16, 79, 136, 8, 17, 73, 123, 71, 134, 107, 131, 51, 22, 127, 113, 111, 101, 49,
    29, 52, 55, 114, 130, 65, 105, 85, 87, 76, 69, 32, 90, 89, 80, 86, 25, 120, 35, 115,
    42, 28, 118, 133, 37, 54, 34, 26, 53, 3, 122, 98, 67, 39, 1, 96, 88, 0, 106, 91,
    72, 24, 119, 19, 99, 103, 83, 60, 6, 27, 78, 82, 74, 47, 48, 112, 21, 7, 9, 4,
    13, 10, 11, 75, 2, 46, 36, 109, 15, 50, 62, 81, 44, 63, 43, 129, 61,
};

// Native 2225 and 2193 have the same property bodies in different orders.
inline constexpr std::array<std::string_view, 13> kP2193ActorPropertyDigests{
    "43cf230b76aeebe4823b1f114fb3eedbd6a7f39f032609ef5cd9870579a67dd3",
    "4801ccca87f0f042f53b1519ec991e1e355428ab5457a06f9535608fd5128c27",
    "4fdc87469b16a58df5c9aa4b3f852c2475d12f26308fc3780c252d056dbd2b1c",
    "52c560eae348926b02794d983e2200477c2b96d96c8903e4f3b3abd88d5192cd",
    "53dcb0b9d61a1a1790c04e032ab6f2ebc42869f64393fbc165728292858f7388",
    "562761075fdc3404e3b3db22b16be3f4d02c5a5c6a6a2683f9ffd8eaf22ea715",
    "668e0a2d30746d799f8f97060364fae7b6be4629cdbdc5f798bca7a457dcd57f",
    "6acf6b4b2826edfe640f8738ed42f016409aebd127fb4eaf51aa07d77a001c03",
    "874960e948d4eb70508e366cd24c3a4e1deff8dbe8e1352605128ef09a367c94",
    "c77ecbcdd0c33fd5e0fb4b248dd0ea4fa6100bfa6e3fa61f2e1199f0c599ffa8",
    "c8cf9b5ecf12b43e87339cd067467305e61213fbd68fabc37b15d6db6c559966",
    "daf23d8a3ce85ba8148060442c678c16a2e2a7444698b9fb1650ed163f142577",
    "e93bbf05d30a6c9797dadce9307408be4aea18509f2a9e7cef569e93f36ab02e",
};

}  // namespace detail

[[nodiscard]] inline bool ConvertP2225ActorCatalogToP2193(
    std::string_view body, std::string& output,
    std::optional<std::string> (*sha256)(std::string_view)) {
  if (!sha256 || body.size() != 8971) return false;
  detail::StartGameCursor cursor(body);
  if (cursor.byte() != 10 || !detail::ReadNetworkNbtString(cursor, body).empty() ||
      cursor.byte() != 9 || detail::ReadNetworkNbtString(cursor, body) != "idlist" ||
      cursor.byte() != 10) return false;
  const auto count_offset = cursor.offset();
  const auto source_count = cursor.signed32();
  constexpr auto& names = detail::kP2193ActorTypes;
  if (source_count != static_cast<std::int32_t>(names.size() + 1) || !cursor.valid())
    return false;

  std::array<std::string_view, names.size()> rows{};
  bool has_ice_ball = false;
  for (std::int32_t index = 0; index < source_count; ++index) {
    const auto start = cursor.offset();
    if (!detail::ReadNetworkNbtPayload(cursor, 10, 2)) return false;
    const auto row = body.substr(start, cursor.offset() - start);
    std::string_view name;
    const auto read_name = [&](std::string_view field, detail::NetworkNbtValueView value) {
      if (field != "id") return true;
      if (!name.empty() || value.type != 8) return false;
      detail::StartGameCursor field_cursor(value.payload);
      name = detail::ReadNetworkNbtString(field_cursor, value.payload);
      return !name.empty() && field_cursor.finished();
    };
    if (!detail::VisitNetworkNbtFields({10, row, 2}, read_name)) return false;
    if (name == "minecraft:ice_ball") {
      if (has_ice_ball) return false;
      has_ice_ball = true;
      continue;
    }
    auto match = std::lower_bound(names.begin(), names.end(), name);
    if (match == names.end() || *match != name) return false;
    auto& slot = rows[match - names.begin()];
    if (!slot.empty()) return false;
    slot = row;
  }
  if (!has_ice_ball || cursor.byte() != 0 || !cursor.finished()) return false;

  std::string converted(body.substr(0, count_offset));
  converted.reserve(8907);
  // Network NBT encodes the signed list count as a zigzag VarInt.
  wire::appendVarUInt32(converted, static_cast<std::uint32_t>(names.size() * 2));
  for (auto rank : detail::kP2193ActorCatalogOrder) converted.append(rows[rank]);
  converted.push_back('\0');
  if (sha256(converted) != "ebc9133f3d233980c4597df37d64f8ef3360c0a107e6d7bf29931dcd430d4010")
    return false;
  output.swap(converted);
  return true;
}

[[nodiscard]] inline bool IsP2193VanillaActorProperty(
    std::string_view body, std::optional<std::string> (*sha256)(std::string_view)) {
  if (!sha256 || body.size() > 250) return false;
  auto digest = sha256(body);
  const auto& known = detail::kP2193ActorPropertyDigests;
  return digest && std::binary_search(known.begin(), known.end(), std::string_view(*digest));
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2193_ACTOR_CATALOG_H_
