#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/P2225PlayerMovementCodec.h"

namespace magicstar::packet_adapters {

enum class P2193WorldUpdateReadStatus { Valid, Malformed, Unsupported, TooLarge };

namespace detail {

inline constexpr std::size_t kP2193UpdateAttributesBodyBudget = 64 * 1024;

inline void ReadP2193UpdateAttributes(PacketCursor& cursor) {
  (void)cursor.var64();  // Runtime ID.
  constexpr std::size_t minimumAttributeBytes = 6 * sizeof(float) + 2;
  constexpr std::size_t minimumModifierBytes = 2 + sizeof(float) + 2 * sizeof(std::int32_t) + 1;
  const auto attributeCount = cursor.count(cursor.var32(), minimumAttributeBytes);
  for (std::uint32_t index = 0; index < attributeCount && cursor.valid(); ++index) {
    for (unsigned field = 0; field < 6; ++field) (void)cursor.finiteFloat();
    cursor.string();  // Attribute name.
    const auto modifierCount = cursor.count(cursor.var32(), minimumModifierBytes);
    for (std::uint32_t modifier = 0; modifier < modifierCount && cursor.valid(); ++modifier) {
      cursor.string();  // Modifier ID.
      cursor.string();  // Modifier name.
      (void)cursor.finiteFloat();
      const auto operation = cursor.little32();
      const auto operand = cursor.little32();
      (void)cursor.boolean();  // Serializable.
      if (operation > 3 || operand > 2) cursor.invalidate();
    }
  }
  (void)cursor.var64();  // Tick.
}

}  // namespace detail

[[nodiscard]] inline P2193WorldUpdateReadStatus ValidateP2193WorldUpdateBodyForP2225(
    std::uint32_t id, std::string_view body) {
  using Status = P2193WorldUpdateReadStatus;
  if (id == 19) {  // MovePlayer.
    movement_detail::MovePlayerView view;
    switch (movement_detail::ParseMovePlayer(body, view)) {
    case PlayerMovementConversionStatus::Converted: {
      if (!view.has_teleport) return Status::Valid;
      // The native command teleport uses the same Undefined actor type in both protocols.
      constexpr std::uint8_t teleportMode = 2;
      constexpr std::uint32_t commandCause = 3;
      constexpr std::uint32_t undefinedActorType = 1;
      detail::PacketCursor teleport(body.substr(view.presence_offset + 1));
      const auto cause = teleport.little32();
      const auto sourceActorType = teleport.little32();
      return view.mode == teleportMode && cause == commandCause && sourceActorType == undefinedActorType
                 ? Status::Valid
                 : Status::Unsupported;
    }
    case PlayerMovementConversionStatus::Malformed:
      return Status::Malformed;
    case PlayerMovementConversionStatus::Unsupported:
      return Status::Unsupported;
    case PlayerMovementConversionStatus::TooLarge:
      return Status::TooLarge;
    }
  }

  const auto budget = id == 29 ? detail::kP2193UpdateAttributesBodyBudget : kPlayerMovementByteBudget;
  if (body.size() > budget) return Status::TooLarge;
  detail::PacketCursor cursor(body);
  switch (id) {
  case 14:  // RemoveActor.
    (void)cursor.signed64();
    break;
  case 18: {  // MoveActorAbsolute.
    (void)cursor.var64();
    const auto flags = cursor.byte();
    if ((flags & 0xf0U) != 0) cursor.invalidate();
    for (unsigned coordinate = 0; coordinate < 3; ++coordinate) (void)cursor.finiteFloat();
    cursor.skip(3);  // Byte-encoded rotations.
    break;
  }
  case 29:  // UpdateAttributes.
    detail::ReadP2193UpdateAttributes(cursor);
    break;
  case 43: {  // SetSpawnPosition.
    const auto spawnType = cursor.signed32();
    if (spawnType != 0 && spawnType != 1) cursor.invalidate();
    // Both positions use signed coordinates, including the default spawn sentinel.
    cursor.vars(7);
    break;
  }
  case 70:  // ChunkRadiusUpdated.
    (void)cursor.signed32();
    break;
  default:
    return Status::Unsupported;
  }
  return cursor.finished() ? Status::Valid : Status::Malformed;
}

}  // namespace magicstar::packet_adapters
