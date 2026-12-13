#pragma once

#include <bitset>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P1001ActorForP2225.h"
#include "MagicStar/PacketAdapters/P1001InventoryToP2225.h"
#include "MagicStar/PacketAdapters/P1001PlayerAppearanceForP2225.h"

namespace magicstar::packet_adapters {
namespace p1001_backend {
inline constexpr std::uint32_t kAddPlayer = 12;
}

namespace detail {

[[nodiscard]] inline bool IsP1001SharedGameType(std::int32_t game_type) {
  switch (game_type) {
    case -1:
    case 0:
    case 1:
    case 2:
    case 5:
    case 6: return true;
    default: return false;
  }
}

}  // namespace detail

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP1001ReferenceAddPlayerToP2225(
    std::string_view body, std::string& output, const P1001ToP2225ItemBinding& binding,
    P1001PlayerUuid& player, const P1001ExactBlockProjection* exact_blocks = nullptr) {
  using namespace detail;
  using Status = P2225InventoryConversionStatus;
  using ActorStatus = P2225ActorDataConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;

  PacketCursor source(body);
  const auto uuid = P1001PlayerUuidFromWire(source.readBytes(P1001PlayerUuid{}.size()));
  source.string();  // Username.
  const auto runtime_id = source.var64();
  source.string();  // Platform chat ID.
  for (unsigned scalar = 0; scalar < 9; ++scalar) source.finiteFloat();
  if (!source.valid() || !uuid || runtime_id == 0) return Status::Malformed;

  P2225InventoryWriter target;
  target.append(body.substr(0, source.offset()));
  P2225InventoryCursor held_item(body.substr(source.offset()));
  const auto held_id = held_item.signed32();
  const auto item_status = AppendP1001LegacyActorItemForP2225(held_id, held_item, target, binding, exact_blocks);
  if (item_status != Status::Converted) return item_status;
  source.skip(held_item.offset());
  const auto after_item = source.offset();
  const auto game_type = source.signed32();

  P1001ActorMetadataSelectors selectors;
  const auto metadata_status = ReadP1001ActorMetadataSelectors(source, "minecraft:player", selectors);
  if (metadata_status == ActorStatus::Unsupported) return Status::Unsupported;
  if (metadata_status != ActorStatus::Converted) return Status::Malformed;
  const auto properties_start = source.offset();
  ReadP2225ActorProperties(source);
  const auto properties_size = source.offset() - properties_start;

  source.skip(8);  // Ability actor unique ID.
  const auto player_permission = source.byte();
  const auto command_permission = source.byte();
  const auto layer_count_offset = source.offset();
  const auto layer_count = source.count(source.byte(), 22);
  const auto layers_start = source.offset();
  constexpr std::uint32_t ability_mask = (1U << 20) - 1;
  std::bitset<6> types;
  bool supported_layers = true;
  for (std::uint32_t index = 0; index < layer_count && source.valid(); ++index) {
    const auto type = source.little16();
    const auto abilities = source.little32();
    const auto values = source.little32();
    for (unsigned scalar = 0; scalar < 3; ++scalar) source.finiteFloat();
    if (!source.valid()) return Status::Malformed;
    if (type >= types.size()) {
      supported_layers = false;
      continue;
    }
    if (types.test(type)) return Status::Malformed;
    types.set(type);
    if (((abilities | values) & ~ability_mask) != 0) supported_layers = false;
  }

  const auto supported_links = ReadP1001ActorLinks(source);
  const auto device_start = source.offset();
  source.string();
  const auto platform = source.little32();
  if (!source.finished()) return Status::Malformed;
  if (selectors.unbound || properties_size != 2 || player_permission > 3 || command_permission > 5 ||
      !supported_layers || !supported_links || !IsP1001SharedGameType(game_type) ||
      !IsP1001SharedPlayerPlatform(platform)) {
    return Status::Unsupported;
  }

  auto copied = after_item;
  for (std::size_t index = 0; index < selectors.count; ++index) {
    const auto [offset, selector] = selectors.insertions[index];
    target.append(body.substr(copied, offset - copied));
    target.append({&selector, 1});
    copied = offset;
  }
  target.append(body.substr(copied, layer_count_offset - copied));
  target.var32(layer_count);
  target.append(body.substr(layers_start, device_start - layers_start));
  target.zero();  // No PassengerOfBlock field in the reference source.
  target.append(body.substr(device_start));
  const auto status = target.finish(output);
  if (status == Status::Converted) player = *uuid;
  return status;
}

}  // namespace magicstar::packet_adapters
