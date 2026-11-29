#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"

namespace magicstar::packet_adapters {

enum class P975BlockActorStatus { kConverted, kMalformed, kUnsupported, kTooLarge };

namespace detail {
inline void AppendP975SignField(std::string& bytes, std::string_view name,
                              NetworkNbtValueView value) {
  bytes.push_back(static_cast<char>(value.type));
  wire::appendVarUInt32(bytes, static_cast<std::uint32_t>(name.size()));
  bytes.append(name);
  bytes.append(value.payload);
}

inline bool ProjectP975SignText(NetworkNbtValueView compound, bool& extraFields,
                               std::string& projected) {
  if (compound.type != 10) return false;
  std::array<std::string_view, 6> names{};
  std::size_t count = 0;
  const auto valid = VisitNetworkNbtFields(compound, [&](std::string_view name,
                                             NetworkNbtValueView value) {
    if (name != "Text" && name != "TextOwner" && name != "IgnoreLighting" &&
        name != "PersistFormatting" && name != "HideGlowOutline" &&
        name != "SignTextColor") {
      extraFields = true;
      return true;
    }
    if (std::find(names.begin(), names.end(), name) != names.end()) return false;
    names[count++] = name;
    const bool text = name == "Text" || name == "TextOwner";
    const bool flag = name == "IgnoreLighting" || name == "PersistFormatting" ||
                      name == "HideGlowOutline";
    if (text) {
      if (value.type != 8) return false;
    } else if (flag) {
      if (value.type != 1 || value.payload.size() != 1 ||
          static_cast<unsigned char>(value.payload[0]) > 1) return false;
    } else if (name == "SignTextColor") {
      if (value.type != 3) return false;
    }
    AppendP975SignField(projected, name, value);
    return true;
  });
  if (valid) projected.push_back('\0');
  return valid;
}

[[nodiscard]] inline P975BlockActorStatus ProjectP975SignBlockActor(
    std::string_view body, std::string& projected, bool& extraFields) {
  using Status = P975BlockActorStatus;
  if (body.size() > 8U * 1024U * 1024U) return Status::kTooLarge;
  StartGameCursor cursor(body);
  std::array<std::int32_t, 3> position{
      cursor.signed32(), cursor.signed32(), cursor.signed32()};
  NetworkNbtValueView root;
  if (!ReadNetworkNbtCompoundView(cursor, body, root) || !cursor.finished())
    return Status::kMalformed;
  projected.assign(body.substr(0, body.size() - root.payload.size()));
  bool sign = false;
  bool has_id = false;
  unsigned coordinates = 0;
  std::array<std::string_view, 9> names{};
  std::size_t count = 0;
  auto valid = VisitNetworkNbtFields(root, [&](std::string_view name,
                                               NetworkNbtValueView value) {
    if (name != "id" && name != "x" && name != "y" && name != "z" &&
        name != "FrontText" && name != "BackText" && name != "Text" &&
        name != "TextOwner" && name != "IsWaxed") {
      extraFields = true;
      return true;
    }
    if (std::find(names.begin(), names.end(), name) != names.end()) return false;
    names[count++] = name;
    std::string text;
    if (name == "id") {
      if (value.type != 8) return false;
      StartGameCursor field(value.payload);
      const auto id = ReadNetworkNbtString(field, value.payload);
      sign = id == "Sign" || id == "HangingSign";
      has_id = true;
    } else if (name == "x" || name == "y" || name == "z") {
      if (value.type != 3) return false;
      const unsigned axis = name == "x" ? 0 : name == "y" ? 1 : 2;
      StartGameCursor field(value.payload);
      if (field.signed32() != position[axis]) return false;
      coordinates |= 1U << axis;
    } else if (name == "FrontText" || name == "BackText") {
      if (!ProjectP975SignText(value, extraFields, text)) return false;
      value.payload = text;
    } else if (name == "Text" || name == "TextOwner") {
      if (value.type != 8) return false;
    } else if (name == "IsWaxed") {
      if (value.type != 1 || value.payload.size() != 1 ||
          static_cast<unsigned char>(value.payload[0]) > 1) return false;
    }
    AppendP975SignField(projected, name, value);
    return true;
  });
  if (!valid || !has_id || coordinates != 7) return Status::kMalformed;
  if (!sign) return Status::kUnsupported;
  projected.push_back('\0');
  return Status::kConverted;
}
}  // namespace detail

// Only sign edits with the verified fields are admitted. BDS owns permissions.
[[nodiscard]] inline P975BlockActorStatus ConvertP975BlockActorDataToP2225(
    std::string_view body, std::string& output) {
  using Status = P975BlockActorStatus;
  bool extraFields = false;
  std::string converted;
  const auto status = detail::ProjectP975SignBlockActor(body, converted, extraFields);
  if (status != Status::kConverted) return status;
  if (extraFields) return Status::kUnsupported;
  output.swap(converted);
  return Status::kConverted;
}

[[nodiscard]] inline P975BlockActorStatus ConvertP2225BlockActorDataToP975(
    std::string_view body, std::string& output) {
  using Status = P975BlockActorStatus;
  if (body.size() > 8U * 1024U * 1024U) return Status::kTooLarge;
  detail::StartGameCursor cursor(body);
  cursor.vars(3);
  detail::NetworkNbtValueView root;
  if (!detail::ReadNetworkNbtCompoundView(cursor, body, root) || !cursor.finished())
    return Status::kMalformed;
  bool sign = false;
  bool seenId = false;
  if (!detail::VisitNetworkNbtFields(root, [&](auto name, auto value) {
    if (name != "id") return true;
    if (seenId || value.type != 8) return false;
    seenId = true;
    detail::StartGameCursor field(value.payload);
    const auto id = detail::ReadNetworkNbtString(field, value.payload);
    sign = id == "Sign" || id == "HangingSign";
    return field.finished();
  })) return Status::kMalformed;
  if (!sign) {
    detail::StartGameCursor native(body);
    native.vars(3);
    if (!detail::ReadNetworkNbtCompound<11>(native) || !native.finished())
      return Status::kUnsupported;
    std::string(body).swap(output);
    return Status::kConverted;
  }
  bool extraFields = false;
  std::string converted;
  const auto status = detail::ProjectP975SignBlockActor(body, converted, extraFields);
  if (status == P975BlockActorStatus::kConverted) output.swap(converted);
  return status;
}

}  // namespace magicstar::packet_adapters
