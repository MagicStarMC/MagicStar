#pragma once

#include <algorithm>
#include "MagicStar/PacketAdapters/P2193/P2193Actor.h"
#include "MagicStar/PacketAdapters/P2225/P2225Animate.h"
#include "MagicStar/PacketAdapters/P2225/P2225Actor.h"
#include "MagicStar/PacketAdapters/P975/P975Item.h"

namespace magicstar::packet_adapters {
namespace detail {
inline bool P975AbilityDataRepresentable(StartGameCursor& cursor) {
  cursor.skip(10);
  auto layers = cursor.count(cursor.var32(), 22);
  // Both pinned SDKs and native Cloudburst agree for canonical single-byte
  // counts. Go 975 uses uint8, whereas the native codec uses varuint.
  if (layers > 127) return false;
  for (std::uint32_t index = 0; index < layers && cursor.valid(); ++index) {
    auto type = cursor.byte();
    auto high = cursor.byte();
    auto abilities = cursor.little32();
    auto values = cursor.little32();
    if (high || type > 5 || ((abilities | values) & ~0xfffffU)) return false;
    for (unsigned scalar = 0; scalar < 3; ++scalar) cursor.finiteFloat();
  }
  return cursor.valid();
}
inline bool P975KnownActor(std::string_view type) {
  // The 2193 directory was cross-checked against 26.20.5 vanilla entity
  // definitions and the legacy built-in actors. Sulfur Cube is experimental
  // in that release and Cushion lacks a 975 vanilla definition.
  return type != "minecraft:sulfur_cube" && type != "minecraft:cushion" &&
      std::binary_search(kP2193ActorTypes.begin(), kP2193ActorTypes.end(), type);
}
inline bool IsPostP121PhysicsAttribute(std::string_view name) {
  return name == "minecraft:air_drag_modifier" || name == "minecraft:friction_modifier" ||
         name == "minecraft:bounciness";
}

struct LegacyActorMetadata {
  std::uint64_t secondFlagsMask = 0x7fff'ffff'ffff'ffffULL;
  std::uint32_t maximumKey = 138;
  enum class ShulkerFields { Current, Legacy };
  ShulkerFields shulker = ShulkerFields::Current;
  enum class SpawnAttributes { Native, EarlyP121 };
  SpawnAttributes spawnAttributes = SpawnAttributes::Native;
};

inline P2225ActorDataConversionStatus WriteLegacyActorEnvelope(
    std::string_view body, const P2225ActorEnvelope& view, std::string& output,
    auto&& writeItem, auto projectBlock, LegacyActorMetadata layout = {}) {
  using Status = P2225ActorDataConversionStatus;
  P2225InventoryWriter writer;
  if (view.item_end) {
    writer.append(body.substr(0, view.item_offset));
    writeItem(view.item, writer);
  }
  if (layout.spawnAttributes == LegacyActorMetadata::SpawnAttributes::EarlyP121) {
    // AddActor carries its own attribute list before metadata, independent of UpdateAttributes.
    StartGameCursor cursor(body);
    cursor.var64();
    cursor.var64();
    cursor.string();
    cursor.skip(10 * sizeof(float));
    writer.append(body.substr(0, cursor.offset()));
    const auto count = cursor.var32();
    std::uint32_t kept = 0;
    std::string attributes;
    for (std::uint32_t i = 0; i < count && cursor.valid(); ++i) {
      const auto start = cursor.offset();
      const auto name = cursor.readString();
      cursor.skip(3 * sizeof(float));
      if (IsPostP121PhysicsAttribute(name)) continue;
      attributes.append(body.substr(start, cursor.offset() - start));
      ++kept;
    }
    if (!cursor.valid() || cursor.offset() != view.metadata_offset) return Status::Malformed;
    writer.var32(kept);
    writer.append(attributes);
  } else {
    writer.append(body.substr(view.item_end, view.metadata_offset - view.item_end));
  }
  P2225InventoryWriter metadata;
  std::uint32_t retained = 0;
  for (auto const& entry : view.metadata) {
    // 139+ has conflicting meanings in 975. Leave those entries out of the
    // target list without losing the spawn, properties or other metadata.
    if (entry.key > layout.maximumKey ||
        ((entry.key == 0 || entry.key == 92) && entry.type != 7) ||
        (entry.key == 23 && entry.type != 2) ||
        (entry.key == 63 && (entry.type != 2 || entry.integer < 0 || entry.integer > 100)))
      continue;

    std::optional<std::uint32_t> block;
    if (entry.key == 16) {
      if (entry.type != 2) continue;
      if (entry.integer != 0) {
        // Slot 16 also carries actor-specific values. A delta alone does not
        // identify the actor, so never guess that its value is a block ID.
        if (CanonicalP2225DisplayMinecartType(view.actor_type).empty()) continue;
        block = projectBlock(std::bit_cast<std::uint32_t>(entry.integer));
        if (!block) continue;
      }
    } else if (entry.key == 23 && entry.integer != 0) {
      block = projectBlock(std::bit_cast<std::uint32_t>(entry.integer));
      if (!block) continue;
    }

    const auto value = body.substr(entry.value_offset, entry.end - entry.value_offset);
    if (layout.shulker == LegacyActorMetadata::ShulkerFields::Legacy && (entry.key == 65 || entry.key == 66)) {
      // Older clients use VarInt for the attach face and a byte for the attached flag.
      if (entry.key == 65 && entry.type == 0 && static_cast<std::uint8_t>(value[0]) <= 5) {
        metadata.var32(65);
        metadata.var32(2);
        P975Signed32(metadata, static_cast<std::uint8_t>(value[0]));
      } else if (entry.key == 66 && entry.type == 1 && detail::PacketCursor(value).little16() <= 1) {
        metadata.var32(66);
        metadata.var32(0);
        if (value[0]) metadata.one();
        else metadata.zero();
      } else continue;
      ++retained;
      continue;
    }
    metadata.append(body.substr(entry.begin, entry.selector_offset - entry.begin));
    if (block) {
      P975Signed32(metadata, std::bit_cast<std::int32_t>(*block));
    } else if (entry.key == 92) {
      // The shared second flag word ends at bit 62 in the pinned 975 schema.
      StartGameCursor flags(value);
      const auto target = std::bit_cast<std::uint64_t>(flags.signed64()) & layout.secondFlagsMask;
      std::string encoded;
      binary::appendVarUInt(encoded, static_cast<std::uint64_t>(target << 1));
      metadata.append(encoded);
    } else {
      metadata.append(value);
    }
    ++retained;
  }
  std::string entries;
  const auto status = metadata.finish(entries);
  if (status != P2225InventoryConversionStatus::Converted) return static_cast<Status>(status);
  writer.var32(retained);
  writer.append(entries);
  auto copied = view.metadata_end;
  if (view.passenger_end) {
    // The target has no block passenger field, including its presence byte.
    writer.append(body.substr(copied, view.passenger_offset - copied));
    copied = view.passenger_end;
  }
  writer.append(body.substr(copied));
  return static_cast<Status>(writer.finish(output));
}
inline P2225ActorDataConversionStatus WriteP975ActorEnvelope(
    std::string_view body, const P2225ActorEnvelope& view, std::string& output,
    const P975ItemResolvers* resolve) {
  if (view.item_end && !resolve) return P2225ActorDataConversionStatus::Unsupported;
  return WriteLegacyActorEnvelope(body, view, output, [&](const auto& item, auto& writer) {
    if (view.hasPlayerEquipment()) WriteP975DisplayItem<P975LegacyItemEncoding>(item, writer, *resolve);
    else WriteP975Item<P975LegacyItemEncoding>(item, writer, *resolve);
  }, ProjectP2225BlockNetworkIdToP975);
}
template <auto Read>
inline P2225ActorDataConversionStatus ConvertP975ActorEnvelope(
    std::string_view body, std::string& output, const P975ItemResolvers* resolve) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
  P2225ActorEnvelope view;
  auto status = Read(body, view);
  if (status != Status::Converted) return status;
  return WriteP975ActorEnvelope(body, view, output, resolve);
}
} // namespace detail
[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2225AddPlayerToP975(
    std::string_view body, std::string& output, const P975ItemResolvers& resolve) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
  detail::P2225ActorEnvelope view;
  auto status = detail::ReadP2225AddPlayer(body, view);
  if (status != Status::Converted) return status;
  detail::StartGameCursor cursor(body);
  cursor.skip(view.metadata_end);
  detail::ReadP2225ActorProperties(cursor);
  if (!detail::P975AbilityDataRepresentable(cursor)) return Status::Unsupported;
  return detail::WriteP975ActorEnvelope(body, view, output, &resolve);
}
[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2225AddActorToP975(
    std::string_view body, std::string& output) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
  detail::P2225ActorEnvelope view;
  auto status = detail::ReadP2225AddActor(body, view);
  if (status != Status::Converted) return status;
  if (!detail::P975KnownActor(view.actor_type)) return Status::Unsupported;
  return detail::WriteP975ActorEnvelope(body, view, output, nullptr);
}
[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2225AddItemActorToP975(
    std::string_view body, std::string& output, const P975ItemResolvers& resolve) {
  return detail::ConvertP975ActorEnvelope<detail::ReadP2225AddItemActor>(body, output, &resolve);
}
[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2225ActorDataToP975(
    std::string_view body, std::string& output) {
  return detail::ConvertP975ActorEnvelope<[](std::string_view bytes, detail::P2225ActorEnvelope& view) {
    return detail::ReadP2225ActorData(bytes, view);
  }>(body, output, nullptr);
}
[[nodiscard]] inline AnimateConversionStatus ConvertP975AnimateFrameToP2225(
    std::string_view frame, std::string& output) {
  return detail::ConvertLegacyAnimateFrameToP2225(frame, output);
}
[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2225UpdateAbilitiesToP975(
    std::string_view body, std::string& output) {
  using Status = P2225ActorDataConversionStatus;
  if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
  detail::StartGameCursor validate(body);
  detail::ReadP2225AbilityData(validate);
  if (!validate.finished()) return Status::Malformed;
  detail::StartGameCursor cursor(body);
  if (!detail::P975AbilityDataRepresentable(cursor)) return Status::Unsupported;
  std::string converted(body);
  output.swap(converted);
  return Status::Converted;
}
} // namespace magicstar::packet_adapters
