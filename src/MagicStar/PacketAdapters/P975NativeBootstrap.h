#ifndef MAGICSTAR_PACKET_ADAPTERS_P975_NATIVE_BOOTSTRAP_H_
#define MAGICSTAR_PACKET_ADAPTERS_P975_NATIVE_BOOTSTRAP_H_

#include <cstdint>
#include <string_view>

#include "MagicStar/PacketAdapters/BootstrapControl.h"
#include "MagicStar/PacketAdapters/NetworkNbtReader.h"
#include "MagicStar/PacketAdapters/P1001StartGameAdapter.h"

namespace magicstar::packet_adapters {

// Trusted native S2C packets only. Pinned Go 1.56.0 / 312cf3a12c0e and
// Cloudburst 7163a6a retain these serializers. This grants no peer authority.
[[nodiscard]] inline bool IsP975NativeBootstrapPacket(std::uint32_t id) {
  switch (id) {
    case 3:   // ServerToClientHandshake: string.
    case 10:  // SetTime: signed varint.
    case 14:  // RemoveActor: signed varlong.
    case 29:  // UpdateAttributes: v729 attribute and modifier schema.
    case 42:  // SetHealth: signed varint.
    case 43:  // SetSpawnPosition.
    case 45:  // Respawn: common state enum, checked below.
    case 46:  // ContainerOpen: target container type checked below.
    case 47:  // ContainerClose: target container type checked below.
    case 48:  // PlayerHotBar.
    case 51:  // ContainerSetData.
    case 59:  // SetCommandsEnabled.
    case 60:  // SetDifficulty.
    case 62:  // SetPlayerGameType: common 0..6 game types.
    case 70:  // ChunkRadiusUpdated.
    case 72:  // GameRulesChanged: named rules and the common three value types.
    case 115: // NetworkStackLatency.
    case 119: // AvailableActorIdentifiers: network NBT, v313 unchanged.
    case 121: // NetworkChunkPublisherUpdate: v544 unchanged.
    case 160: // PlayerFog: named resource-pack fog stack.
    case 165: // SyncActorProperty: network NBT property definitions.
    case 188: // UpdateAdventureSettings: five booleans.
    case 191: // FeatureRegistry: names and binary JSON.
    case 302: // TrimData: requires the identifier policy below.
    case 313: // JigsawStructureData: network NBT, no numeric block palette.
    case 314: // CurrentStructureFeature: identifier string.
    case 320: // CameraAimAssistPresets: requires the identifier policy below.
    case 337: // VoxelShapes: packet-local shape IDs, not block runtime IDs.
      return true;
    // 122 deliberately excluded: chunk-generation surface builders changed.
    default: return false;
  }
}

[[nodiscard]] inline bool IsP975ContainerType(std::int8_t type) {
  return type == -9 || type == -1 || (type >= 0 && type <= 36);
}

enum class P975NativeIdentifierKind { Item, Block, Actor, BlockTag, ActorFamily };

// Names are identities too. The caller must bind this to its target catalog;
// absent policy rejects every referenced item/block/actor, including vanilla.
struct P975NativeIdentifierPolicy {
  const void* context = nullptr;
  bool (*accepts)(const void*, P975NativeIdentifierKind, std::string_view) = nullptr;
};

[[nodiscard]] inline bool ValidateP975NativeBootstrapBody(
    std::uint32_t id, std::string_view body,
    const P975NativeIdentifierPolicy& identifiers = {}) {
  if (!IsP975NativeBootstrapPacket(id) || body.size() > 8U * 1024U * 1024U)
    return false;
  detail::StartGameCursor c(body);
  bool supported = true;
  const auto text = [&]() {
    const auto size = c.var32();
    const auto start = c.offset();
    c.skip(size);
    return c.valid() ? body.substr(start, size) : std::string_view{};
  };
  const auto reference = [&](P975NativeIdentifierKind kind) {
    const auto name = text();
    if (!identifiers.accepts || !identifiers.accepts(identifiers.context, kind, name))
      supported = false;
  };
  const auto strings = [&]() {
    const auto count = c.count(c.var32(), 1);
    for (std::uint32_t i = 0; i < count && c.valid(); ++i) c.string();
  };
  const auto references = [&](P975NativeIdentifierKind kind) {
    const auto count = c.count(c.var32(), 1);
    for (std::uint32_t i = 0; i < count && c.valid(); ++i) reference(kind);
  };
  switch (id) {
    case 45:
      for (unsigned i = 0; i < 3; ++i) c.finiteFloat();
      supported = c.byte() <= 2; c.var64(); break;
    case 46:
      c.byte();
      supported = IsP975ContainerType(static_cast<std::int8_t>(c.byte()));
      c.vars(3); c.var64(); break;
    case 47:
      c.byte();
      supported = IsP975ContainerType(static_cast<std::int8_t>(c.byte()));
      c.boolean(); break;
    case 62: {
      const auto type = c.signed32();
      supported = type >= 0 && type <= 6; break;
    }
    case 72: {
      const auto count = c.count(c.var32(), 4);
      for (std::uint32_t i = 0; i < count && c.valid(); ++i) {
        c.string(); c.boolean();
        switch (c.var32()) {
          case 1: c.boolean(); break;
          case 2: c.skip(4); break;
          case 3: c.finiteFloat(); break;
          default: return false;
        }
      }
      break;
    }
    case 160: strings(); break;
    case 165: case 313:
      if (!detail::ReadNetworkNbtCompound(c)) return false;
      break;
    case 314: c.string(); break;
    case 302: {
      auto count = c.count(c.var32(), 2);
      for (std::uint32_t i = 0; i < count && c.valid(); ++i) {
        reference(P975NativeIdentifierKind::Item); c.string();
      }
      count = c.count(c.var32(), 3);
      for (std::uint32_t i = 0; i < count && c.valid(); ++i) {
        c.string(); c.string(); reference(P975NativeIdentifierKind::Item);
      }
      break;
    }
    case 320: {
      const auto count = c.count(c.var32(), 7);
      constexpr P975NativeIdentifierKind kinds[] = {P975NativeIdentifierKind::Actor,
          P975NativeIdentifierKind::Block, P975NativeIdentifierKind::BlockTag,
          P975NativeIdentifierKind::ActorFamily};
      for (std::uint32_t i = 0; i < count && c.valid(); ++i) {
        c.string();
        for (const auto kind : kinds) {
          const auto priorities = c.count(c.var32(), 5);
          for (std::uint32_t j = 0; j < priorities && c.valid(); ++j) {
            reference(kind); c.skip(4);
          }
        }
        if (c.boolean()) c.skip(4);
        if (c.boolean()) c.skip(4);
      }
      const auto presets = c.count(c.var32(), 9);
      for (std::uint32_t i = 0; i < presets && c.valid(); ++i) {
        c.string();
        references(P975NativeIdentifierKind::Block);
        references(P975NativeIdentifierKind::Actor);
        references(P975NativeIdentifierKind::BlockTag);
        references(P975NativeIdentifierKind::ActorFamily);
        references(P975NativeIdentifierKind::Actor);
        const auto settings = c.count(c.var32(), 2);
        for (std::uint32_t j = 0; j < settings && c.valid(); ++j) {
          reference(P975NativeIdentifierKind::Item); c.string();
        }
        if (c.boolean()) c.string();
        if (c.boolean()) c.string();
      }
      supported = supported && c.byte() <= 1; break;
    }
    case 337: {
      const auto shapes = c.count(c.var32(), 7);
      for (std::uint32_t i = 0; i < shapes && c.valid(); ++i) {
        c.skip(3); c.skip(c.var32());
        for (unsigned axis = 0; axis < 3; ++axis) {
          const auto coordinates = c.count(c.var32(), 4);
          for (std::uint32_t j = 0; j < coordinates && c.valid(); ++j) c.finiteFloat();
        }
      }
      const auto names = c.count(c.var32(), 3);
      for (std::uint32_t i = 0; i < names && c.valid(); ++i) {
        c.string(); c.skip(2);
      }
      c.skip(2); break;
    }
    default: return true; // Existing trusted native schemas retain their policy.
  }
  return supported && c.finished();
}

// Explicit p975 grammar selection, independently checked against its SDK. The
// shared parser must never implicitly expand p975's admitted packet set.
[[nodiscard]] inline BootstrapControlStatus InspectP975BootstrapControlFrame(
    std::string_view frame, BootstrapControlFrame& output) {
  if (frame.size() > kBootstrapControlFrameBudget)
    return BootstrapControlStatus::kTooLarge;
  std::size_t offset = 0;
  const auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
  if (!header || *header > 0x3fffU) return BootstrapControlStatus::kMalformed;
  switch (*header & 0x3ffU) {
    case 4: case 33: case 45: case 69: case 113: case 115: case 312: case 321:
      break;
    case 47:
      if (frame.size() - offset == 3 &&
          !IsP975ContainerType(static_cast<std::int8_t>(frame[offset + 1])))
        return BootstrapControlStatus::kUnsupported;
      break;
    default: return BootstrapControlStatus::kUnsupported;
  }
  return InspectBootstrapControlFrame(frame, output);
}

// Syntax only: caller binds the authenticated primary player and delegates
// permissions, inventory ownership and form IDs to the native handlers.
[[nodiscard]] inline bool ValidateP975PlayerRequest(
    std::uint32_t id, std::string_view body, std::uint64_t player_runtime_id) {
  if (body.size() > 1024 * 1024 || player_runtime_id == 0) return false;
  if (id == 36 || id == 152) {
    std::size_t offset = 0;
    const auto runtime = wire::readVarUInt<std::uint64_t>(body, offset);
    if (!runtime || *runtime != player_runtime_id) return false;
    body.remove_prefix(offset);
  }
  detail::StartGameCursor cursor(body);
  const auto slice = [&]() {
    const auto size = cursor.var32();
    const auto start = cursor.offset();
    cursor.skip(size);
    return cursor.valid() ? body.substr(start, size) : std::string_view{};
  };
  bool supported = true;
  switch (id) {
    case 36: {
      const auto action = cursor.signed32();
      cursor.vars(7); // Two BlockPos and BlockFace retain varint bits.
      supported = (action >= 0 && action <= 35) || action == 37;
      break;
    }
    case 47:
      cursor.byte();
      supported = IsP975ContainerType(static_cast<std::int8_t>(cursor.byte()));
      cursor.boolean();
      break;
    case 48:
      cursor.var32(); cursor.byte(); cursor.boolean();
      break;
    case 77: {
      const auto command = slice();
      const auto origin = slice();
      cursor.skip(16); slice(); cursor.skip(8); cursor.boolean();
      const auto version = slice();
      // Only these target command-version names are evidenced here.
      supported = !command.empty() && origin == "player" &&
                  (version == "latest" || version == "initial");
      break;
    }
    case 101:
      cursor.var32();
      if (cursor.boolean()) slice();
      if (cursor.boolean()) supported = cursor.byte() <= 1;
      break;
    case 102:
      break;
    case 140:
      slice(); cursor.boolean();
      break;
    case 152: {
      const auto count = cursor.count(cursor.var32(), 16);
      cursor.skip(static_cast<std::size_t>(count) * 16);
      break;
    }
    default: return false;
  }
  return cursor.finished() && supported;
}

} // namespace magicstar::packet_adapters

#endif // MAGICSTAR_PACKET_ADAPTERS_P975_NATIVE_BOOTSTRAP_H_
