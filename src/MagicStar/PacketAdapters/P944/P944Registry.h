#ifndef MAGICSTAR_PACKET_ADAPTERS_P944_REGISTRY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P944_REGISTRY_H_

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "MagicStar/PacketAdapters/P944/Data/P944RegistryData.h"
#include "MagicStar/PacketAdapters/P924/Data/P924RegistryData.h"
#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/Common/BlockProjection.h"
#include "MagicStar/PacketAdapters/P2225/P2225ItemRegistry.h"

namespace magicstar::packet_adapters {

using P944RegistryStatus = P2168ItemRegistryStatus;
using P944RegistrySha256 = std::optional<std::string> (*)(std::string_view);
enum class Legacy924Or944 { P924, P944 };
struct P944PreparedItemRegistry;
[[nodiscard]] inline P944RegistryStatus PrepareP944ItemRegistry(
    std::string_view, P944RegistrySha256, P944PreparedItemRegistry&,
    Legacy924Or944 = Legacy924Or944::P944);

[[nodiscard]] constexpr std::optional<std::uint32_t> P924BlockId(std::optional<std::uint32_t> projected) {
  return projected == detail::kBlockIntroducedIn944 ? std::nullopt : projected;
}

class P944ItemBinding {
 public:
  P944ItemBinding(const P944ItemBinding&) = delete;
  P944ItemBinding& operator=(const P944ItemBinding&) = delete;

  [[nodiscard]] std::optional<std::string_view> FindName(std::int32_t id) const {
    const auto* fact = FindSource(id);
    return fact ? std::optional(fact->name) : std::nullopt;
  }

  [[nodiscard]] bool ContainsName(std::string_view name) const {
    if (target_ == Legacy924Or944::P924 && name == detail::kItemIntroducedIn944) return false;
    const auto& facts = detail::kP944Items;
    const auto found = std::lower_bound(facts.begin(), facts.end(), name,
        [](const auto& fact, std::string_view key) { return fact.name < key; });
    return found != facts.end() && found->name == name;
  }

  [[nodiscard]] std::optional<std::int16_t> TargetId(std::int32_t id) const {
    const auto* fact = FindSource(id);
    if (!fact) return std::nullopt;
    return target_ == Legacy924Or944::P924 ? fact->target_id : fact->source_id;
  }

  [[nodiscard]] const detail::P944ItemIdentity* FindIncoming(std::int16_t id) const {
    if (target_ == Legacy924Or944::P944) return FindSource(id);
    const auto found = std::lower_bound(targetIds_.begin(), targetIds_.end(), id,
        [](auto fact, std::int16_t key) { return fact->target_id < key; });
    return found != targetIds_.end() && (*found)->target_id == id ? *found : nullptr;
  }

  [[nodiscard]] std::size_t size() const { return ids_.size(); }
  [[nodiscard]] Legacy924Or944 target() const { return target_; }

 private:
  friend P944RegistryStatus PrepareP944ItemRegistry(
      std::string_view, P944RegistrySha256, P944PreparedItemRegistry&, Legacy924Or944);

  [[nodiscard]] const detail::P944ItemIdentity* FindSource(std::int32_t id) const {
    const auto found = std::lower_bound(ids_.begin(), ids_.end(), id,
        [](auto fact, std::int32_t key) { return fact->source_id < key; });
    return found != ids_.end() && (*found)->source_id == id ? *found : nullptr;
  }

  explicit P944ItemBinding(Legacy924Or944 target) : target_(target) {
    ids_.reserve(detail::kP944Items.size());
    for (const auto& fact : detail::kP944Items) {
      if (target_ != Legacy924Or944::P924 || fact.name != detail::kItemIntroducedIn944) ids_.push_back(&fact);
    }
    std::sort(ids_.begin(), ids_.end(),
        [](auto left, auto right) { return left->source_id < right->source_id; });
    if (target_ == Legacy924Or944::P924) {
      targetIds_ = ids_;
      std::sort(targetIds_.begin(), targetIds_.end(),
          [](auto left, auto right) { return left->target_id < right->target_id; });
    }
  }
  Legacy924Or944 target_;
  std::vector<const detail::P944ItemIdentity*> ids_;
  std::vector<const detail::P944ItemIdentity*> targetIds_;
};

struct P944PreparedItemRegistry {
  std::string body;
  std::shared_ptr<const P944ItemBinding> binding;
};

namespace detail {

struct P944ComponentField {
  NetworkNbtValueView value;
  std::string_view encoded;
};

[[nodiscard]] inline std::optional<P944ComponentField> FindP944ComponentField(
    NetworkNbtValueView compound, std::string_view wanted) {
  if (compound.type != 10 || compound.depth >= 64) return std::nullopt;
  StartGameCursor cursor(compound.payload);
  std::optional<P944ComponentField> found;
  while (cursor.valid()) {
    const auto start = cursor.offset();
    const auto type = cursor.byte();
    if (type == 0) return cursor.finished() ? found : std::nullopt;
    const auto name = ReadNetworkNbtString(cursor, compound.payload);
    const auto payload_start = cursor.offset();
    if (!ReadNetworkNbtPayload(cursor, type, compound.depth + 1)) return std::nullopt;
    if (name == wanted) {
      if (found) return std::nullopt;
      found = P944ComponentField{
          {type, compound.payload.substr(payload_start, cursor.offset() - payload_start), compound.depth + 1},
          compound.payload.substr(start, cursor.offset() - start)};
    }
  }
  return std::nullopt;
}

// Only the eight reviewed vanilla definitions use this projection. The caller
// first pins the complete native registry; other server component schemas must
// never be changed by matching an arbitrary tag name.
[[nodiscard]] inline bool ConvertP944ItemComponents(
    std::string_view name, std::string_view body, std::string& output) {
  if (name != "minecraft:apple" && !name.ends_with("_spear")) {
    output.assign(body);
    return true;
  }
  StartGameCursor cursor(body);
  NetworkNbtValueView root;
  if (!ReadNetworkNbtCompoundView(cursor, body, root) || !cursor.finished()) return false;
  const auto components = FindP944ComponentField(root, "components");
  if (!components) return false;
  const auto modifiers = FindP944ComponentField(components->value, "minecraft:use_modifiers");
  if (!modifiers) return false;
  const auto start_using = FindP944ComponentField(modifiers->value, "start_using");
  if (!start_using || start_using->value.type != 8) return false;
  StartGameCursor start_value(start_using->value.payload);
  if (ReadNetworkNbtString(start_value, start_using->value.payload) != "always" ||
      !start_value.finished()) return false;

  struct Patch { std::size_t offset; std::size_t size; std::string replacement; };
  std::vector<Patch> patches;
  auto patch = [&](std::string_view encoded, std::string replacement) {
    patches.push_back({static_cast<std::size_t>(encoded.data() - body.data()),
                       encoded.size(), std::move(replacement)});
  };
  patch(start_using->encoded, {});
  if (name.ends_with("_spear")) {
    const auto repairable = FindP944ComponentField(components->value, "minecraft:repairable");
    if (!repairable) return false;
    const auto repairs = FindP944ComponentField(repairable->value, "repair_items");
    unsigned count = 0;
    if (!repairs || !VisitNetworkNbtList(repairs->value, [&](NetworkNbtValueView repair) {
          const auto amount = FindP944ComponentField(repair, "repair_amount");
          if (!amount || amount->value.type != 8) return false;
          std::string replacement;
          auto named_tag = [&](std::uint8_t type, std::string_view tag_name) {
            replacement.push_back(static_cast<char>(type));
            wire::appendVarUInt32(replacement, static_cast<std::uint32_t>(tag_name.size()));
            replacement.append(tag_name);
          };
          named_tag(10, "repair_amount");
          named_tag(8, "expression");
          replacement.append(amount->value.payload);
          named_tag(2, "version");
          replacement.append("\x0d\0\0", 3);  // LE short 13 and compound end.
          patch(amount->encoded, std::move(replacement));
          ++count;
          return true;
        }) || count != 2) return false;
  }
  std::sort(patches.begin(), patches.end(),
      [](const auto& left, const auto& right) { return left.offset > right.offset; });
  std::string converted(body);
  for (const auto& edit : patches) converted.replace(edit.offset, edit.size, edit.replacement);
  output.swap(converted);
  return true;
}

}  // namespace detail

[[nodiscard]] inline P944RegistryStatus PrepareP944ItemRegistry(
    std::string_view body, P944RegistrySha256 sha256, P944PreparedItemRegistry& output,
    Legacy924Or944 target) {
  std::vector<detail::P2225ItemRegistryEntryView> entries;
  const auto status = detail::ReadP2225ItemRegistry(body, entries);
  if (status != P944RegistryStatus::Converted) return status;
  if (!sha256) return P944RegistryStatus::Unsupported;
  const auto digest = sha256(body);
  if (!digest || *digest != detail::kP944NativeItemRegistrySha256)
    return P944RegistryStatus::Unsupported;

  std::shared_ptr<const P944ItemBinding> binding(new P944ItemBinding(target));
  std::string converted;
  wire::appendVarUInt32(converted, static_cast<std::uint32_t>(binding->size()));
  std::size_t count = 0;
  for (const auto& entry : entries) {
    const auto& facts = detail::kP944Items;
    const auto fact = std::lower_bound(facts.begin(), facts.end(), entry.name,
        [](const auto& candidate, std::string_view name) { return candidate.name < name; });
    if (fact == facts.end() || fact->name != entry.name ||
        (target == Legacy924Or944::P924 && entry.name == detail::kItemIntroducedIn944)) continue;
    if (fact->source_id != entry.item_id) return P944RegistryStatus::Unsupported;
    std::string components;
    if (!detail::ConvertP944ItemComponents(entry.name, entry.raw_nbt, components))
      return P944RegistryStatus::Unsupported;
    const auto prefix = entry.raw_entry.substr(0, entry.raw_entry.size() - entry.raw_nbt.size());
    if (prefix.size() + components.size() > kP2168ItemRegistryBodyBudget - converted.size())
      return P944RegistryStatus::TooLarge;
    if (target == Legacy924Or944::P924) {
      // The legacy registry encodes a fixed LE16 item ID after the name string.
      const auto idOffset = static_cast<std::size_t>(entry.name.data() - prefix.data()) + entry.name.size();
      const auto bits = std::bit_cast<std::uint16_t>(fact->target_id);
      converted.append(prefix.substr(0, idOffset));
      converted.push_back(static_cast<char>(bits));
      converted.push_back(static_cast<char>(bits >> 8));
      converted.append(prefix.substr(idOffset + 2));
    } else {
      converted.append(prefix);
    }
    converted.append(components);
    ++count;
  }
  if (count != binding->size()) return P944RegistryStatus::Unsupported;
  // Publish the body and its matching immutable connection binding together.
  output.body.swap(converted);
  output.binding.swap(binding);
  return P944RegistryStatus::Converted;
}

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225BlockToP944(std::uint32_t id) {
  return ProjectBlockNetworkId(detail::kP944BlockProjectionRows, id);
}

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP944(std::uint32_t id) {
  if (auto target = ProjectTerrainBlock(detail::kP944BlockProjectionRows, detail::kP944TerrainAliases, id))
    return target;
  // The pinned residual states are sulfur/cinnabar. Unknown source IDs are
  // still rejected, and this display substitution never enters item encoding.
  if (FindBlockProjectionRow(detail::kP944BlockProjectionRows, id)) return 0x80310e21U;
  return std::nullopt;
}

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225BlockToP924(std::uint32_t id) {
  return P924BlockId(ProjectP2225BlockToP944(id));
}

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP924(std::uint32_t id) {
  auto projected = ProjectP2225TerrainToP944(id);
  // An unavailable plant has no collision; limit the air substitution to display.
  return projected == detail::kBlockIntroducedIn944 ? ProjectP2225TerrainToP944(0xdbf44120U) : projected;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P944_REGISTRY_H_
