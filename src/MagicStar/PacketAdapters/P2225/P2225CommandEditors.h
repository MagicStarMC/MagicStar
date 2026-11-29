#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool IsP2225KnownCommandVersion(
    std::string_view version) {
  // Both pinned native readers accept these names. "latest" deliberately uses
  // backend command semantics, matching the commands advertised by that server.
  constexpr std::string_view kVersions[] = {
      "initial",
      "tprotationclamping",
      "newbedrockcmdsystem",
      "executeusesvec3",
      "clonefixes",
      "updateaquatic",
      "entityselectorusesvec3",
      "containersdontdropitemsanymore",
      "filtersobeydimensions",
      "executeandblockcommandandselfselectorfixes",
      "instanteffectsuseticks",
      "dontregisterbrokenfunctioncommands",
      "clearspawnpointcommand",
      "cloneandteleportrotationfixes",
      "teleportdimensionfixes",
      "cloneupdateblockandtimefixes",
      "cloneintersectfix",
      "functionexecuteorderandchestslotfix",
      "nontickingareasnolongerconsideredloaded",
      "spreadplayershazardandresolveplayerbynamefix",
      "waterloggingaddedtostructurecommand",
      "selectordistancefilteredandrelativerotationfix",
      "executeifscorefixes",
      "changestocommandoriginrotation",
      "removeauxvalueparameterfromblockcommands",
      "volumeselectorfixes",
      "enablesummonrotation",
      "summoncommanddefaultrotation",
      "positionaldimensionfiltering",
      "commandselectorhasitemfilternolongercallssameitemfunction",
      "blockstateequals",
      "executedetectconditionsubcommandnotallownonloadedblocks",
      "removesuicidekeyword",
      "clonecontainerblockentityremovalfix",
      "stopsoundmusicfix",
      "spreadplayersstuckingroundfixandmaxheightparameter",
      "locatestructureoutput",
      "postblockflattening",
      "testforblockcommanddoesnotignoreblockstate",
      "latest",
  };
  for (const auto known : kVersions) {
    if (version == known) return true;
  }
  return false;
}

[[nodiscard]] inline std::optional<std::string_view> ReadP2225PlayerCommandVersion(
    std::string_view body) {
  detail::PacketCursor cursor(body);
  const auto command = cursor.readString();
  const auto origin = cursor.readString();
  cursor.skip(16);  // Command-instance UUID, independent of the login UUID.
  cursor.string();
  cursor.skip(8);
  cursor.boolean();
  const auto version = cursor.readString();
  if (!cursor.finished() || command.empty() || origin != "player") return std::nullopt;
  return version;
}

namespace detail {

[[nodiscard]] inline bool ReadP2225StructureSettings(PacketCursor& cursor) {
  constexpr std::uint32_t kMaxPaletteNameBytes = 256;
  const auto palette_name_bytes = cursor.var32();
  if (palette_name_bytes > kMaxPaletteNameBytes) return false;
  cursor.skip(palette_name_bytes);
  cursor.booleans(3);
  cursor.vars(6);  // Signed size and offset, three axes each.
  cursor.var64();  // Last editor's signed unique ID.
  const auto rotation = cursor.byte();
  const auto mirror = cursor.byte();
  const auto animation = cursor.byte();
  cursor.finiteFloat();  // Animation seconds.
  cursor.finiteFloat();  // Integrity.
  cursor.skip(4);  // Seed bits must reach the native reader unchanged.
  for (unsigned axis = 0; axis < 3; ++axis) cursor.finiteFloat();
  return cursor.valid() && rotation <= 3 && mirror <= 3 && animation <= 2;
}


[[nodiscard]] inline bool ReadCommandBlockUpdateFields(PacketCursor& cursor) {
  if (cursor.boolean()) {
    cursor.vars(3);
    if (cursor.var32() > 2) return false;
    cursor.booleans(2);
  } else {
    cursor.var64();  // A command-block minecart has a runtime ID.
  }
  cursor.string();  // Command.
  cursor.string();  // Last output.
  cursor.string();  // Original name.
  cursor.string();  // Legacy filtered string, with no presence flag.
  cursor.boolean();
  cursor.skip(4);  // Signed little-endian tick delay.
  cursor.boolean();
  return cursor.valid();
}

[[nodiscard]] inline bool ReadStructureBlockUpdateFields(PacketCursor& cursor) {
  cursor.vars(3);
  cursor.string();
  // The native editor distinguishes an absent filtered name from an empty one.
  if (cursor.boolean()) cursor.string();
  cursor.string();  // Data field.
  cursor.booleans(2);
  const auto type = cursor.signed32();
  if (type < 0 || type > 5 || !ReadP2225StructureSettings(cursor)) return false;
  if (cursor.byte() > 1) return false;  // Redstone save mode.
  cursor.booleans(2);  // Trigger and waterlogged.
  return cursor.valid();
}

template <typename ReadMessageTail>
[[nodiscard]] inline std::optional<std::uint32_t> ReadCommandOutputAfterOrigin(
    PacketCursor& cursor, ReadMessageTail read_message_tail) {
  cursor.skip(16);  // Command-instance UUID.
  cursor.string();  // Request ID.
  cursor.skip(8);  // Actor unique ID.
  const auto type = cursor.readString();
  if (type != "none" && type != "lastoutput" && type != "silent" &&
      type != "alloutput" && type != "dataset") return std::nullopt;
  cursor.skip(4);  // Success count.
  const auto messages = cursor.count(cursor.var32(), 3);
  for (std::uint32_t index = 0; index < messages && cursor.valid(); ++index) {
    cursor.string();
    cursor.boolean();
    const auto parameters = cursor.count(cursor.var32(), 1);
    for (std::uint32_t parameter = 0; parameter < parameters && cursor.valid(); ++parameter)
      cursor.string();
    if (cursor.valid()) read_message_tail(cursor);
  }
  if (cursor.boolean()) cursor.string();  // Dataset.
  if (!cursor.finished()) return std::nullopt;
  return messages;
}

[[nodiscard]] inline bool ValidatePlayerCommandOutput(std::string_view body) {
  PacketCursor cursor(body);
  return cursor.readString() == "player" &&
         ReadCommandOutputAfterOrigin(cursor, [](PacketCursor&) {}).has_value();
}

}  // namespace detail
}  // namespace magicstar::packet_adapters
