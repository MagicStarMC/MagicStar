#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/FixtureEnvelope.h"
#include "MagicStar/PacketAdapters/NetworkNbtReader.h"

namespace magicstar::packet_adapters {

enum class P1001ActorIdentifiersStatus { Converted, Malformed, Unsupported, TooLarge };

inline constexpr std::size_t kP1001ActorIdentifiersBodyBudget = 1024 * 1024;

namespace detail {

inline constexpr std::string_view kP1001ActorIdentifiersClientSha256 =
    "5f01f36caa4ea927e62a544b9e887415bdc43c3d4a7a3e994299871d589036bb";

struct P1001ActorIdentifierProfile {
  std::string_view base_id;
  std::int32_t runtime_id;
  bool has_spawn_egg;
  bool summonable;

  bool operator==(const P1001ActorIdentifierProfile&) const = default;
};

using P1001ActorIdentifierCatalog = std::map<std::string_view, P1001ActorIdentifierProfile>;

[[nodiscard]] inline bool ReadP1001ActorIdentifier(
    NetworkNbtValueView row, P1001ActorIdentifierCatalog& catalog) {
  constexpr std::array<std::string_view, 5> names{"id", "bid", "rid", "hasspawnegg", "summonable"};
  std::array<NetworkNbtValueView, names.size()> fields{};
  if (!VisitNetworkNbtFields(row, [&](std::string_view name, NetworkNbtValueView value) {
        const auto match = std::ranges::find(names, name);
        if (match == names.end()) return false;
        auto& field = fields[static_cast<std::size_t>(match - names.begin())];
        if (field.type != 0) return false;
        field = value;
        return true;
      })) {
    return false;
  }

  const auto& [id, base_id, runtime_id, spawn_egg, summonable] = fields;
  if (id.type != 8 || base_id.type != 8 || runtime_id.type != 3 ||
      spawn_egg.type != 1 || summonable.type != 1) {
    return false;
  }
  const auto name = PacketCursor(id.payload).readString();
  if (name.empty()) return false;

  PacketCursor spawn_egg_cursor(spawn_egg.payload);
  PacketCursor summonable_cursor(summonable.payload);
  const bool has_spawn_egg = spawn_egg_cursor.boolean();
  const bool can_summon = summonable_cursor.boolean();
  if (!spawn_egg_cursor.finished() || !summonable_cursor.finished()) return false;

  const P1001ActorIdentifierProfile profile{
      PacketCursor(base_id.payload).readString(),
      PacketCursor(runtime_id.payload).signed32(),
      has_spawn_egg,
      can_summon,
  };
  return catalog.emplace(name, profile).second;
}

[[nodiscard]] inline bool ReadP1001ActorIdentifierCatalog(
    std::string_view body, P1001ActorIdentifierCatalog& catalog) {
  PacketCursor cursor(body);
  if (cursor.byte() != 10) return false;
  const auto root_name = cursor.readString();
  if (!cursor.valid() || !root_name.empty()) return false;
  const auto root_payload = body.substr(cursor.offset());

  NetworkNbtValueView identifiers;
  if (!VisitNetworkNbtFields({10, root_payload, 0},
                            [&](std::string_view name, NetworkNbtValueView value) {
                              if (name != "idlist" || value.type != 9 || identifiers.type != 0)
                                return false;
                              identifiers = value;
                              return true;
                            })) {
    return false;
  }
  return VisitNetworkNbtList(identifiers, [&](NetworkNbtValueView row) {
           return ReadP1001ActorIdentifier(row, catalog);
         }) &&
         !catalog.empty();
}

}  // namespace detail

// Rows bind actor names to their client profiles. An exact subset can retain
// the backend's order because the client already knows each advertised row.
[[nodiscard]] inline P1001ActorIdentifiersStatus ConvertP1001ActorIdentifiersToP2225(
    std::string_view body, std::string_view client_catalog, std::string& output) {
  using Status = P1001ActorIdentifiersStatus;
  if (body.size() > kP1001ActorIdentifiersBodyBudget ||
      client_catalog.size() > kP1001ActorIdentifiersBodyBudget) {
    return Status::TooLarge;
  }

  detail::P1001ActorIdentifierCatalog backend;
  if (!detail::ReadP1001ActorIdentifierCatalog(body, backend)) return Status::Malformed;

  const auto client_bytes = std::span(
      reinterpret_cast<const std::uint8_t*>(client_catalog.data()), client_catalog.size());
  if (sha256Hex(client_bytes) != detail::kP1001ActorIdentifiersClientSha256)
    return Status::Unsupported;

  detail::P1001ActorIdentifierCatalog client;
  if (!detail::ReadP1001ActorIdentifierCatalog(client_catalog, client))
    return Status::Unsupported;

  for (const auto& [name, profile] : backend) {
    const auto target = client.find(name);
    if (target == client.end() || target->second != profile) return Status::Unsupported;
  }

  std::string converted(body);
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
