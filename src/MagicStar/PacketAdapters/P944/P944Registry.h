#ifndef MAGICSTAR_PACKET_ADAPTERS_P944_REGISTRY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P944_REGISTRY_H_

#include <algorithm>
#include <array>
#include <bitset>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "MagicStar/PacketAdapters/P944/Data/P944RegistryData.h"
#include "MagicStar/PacketAdapters/P924/Data/P924RegistryData.h"
#include "MagicStar/PacketAdapters/P121/Data/P121RegistryDelta.h"
#include "MagicStar/PacketAdapters/P121/Data/P685Terrain.h"
#include "MagicStar/PacketAdapters/P121/Data/P819NativeRegistryOrder.h"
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
    Legacy924Or944 = Legacy924Or944::P944, int requestedProtocol = 0);

// Allows a caller to track digest availability without changing conversion
// statuses, exposing hash input, or changing the ordinary function pointer API.
template <typename Digest>
[[nodiscard]] inline P944RegistryStatus PrepareP944ItemRegistryWithDigest(
    std::string_view, Digest&&, P944PreparedItemRegistry&, Legacy924Or944, int);

[[nodiscard]] constexpr std::optional<std::uint32_t> P924BlockId(std::optional<std::uint32_t> projected) {
  return projected == detail::kBlockIntroducedIn944 ? std::nullopt : projected;
}

namespace detail {
[[nodiscard]] inline std::optional<std::int16_t> ProjectLegacyItemId(
    const P944ItemIdentity& fact, int protocol, const P121RegistryDelta* delta) {
  if (protocol == 944) return fact.source_id;
  if (fact.name == kItemIntroducedIn944) return std::nullopt;
  if (!delta) return fact.target_id;
  const auto& removed = delta->removedItems;
  const auto gone = std::lower_bound(removed.begin(), removed.end(), fact.name,
      [](const auto& row, std::string_view name) { return row.name < name; });
  if (gone != removed.end() && gone->name == fact.name) return std::nullopt;
  const auto& ranges = delta->changedItemIds;
  const auto changed = std::lower_bound(ranges.begin(), ranges.end(), fact.target_id,
      [](const auto& range, std::int16_t id) { return range.lastBaseId < id; });
  if (changed != ranges.end() && changed->firstBaseId <= fact.target_id) {
    return static_cast<std::int16_t>(changed->firstTargetId + fact.target_id - changed->firstBaseId);
  }
  return fact.target_id;
}
}  // namespace detail

class P944ItemBinding {
 public:
  P944ItemBinding(const P944ItemBinding&) = delete;
  P944ItemBinding& operator=(const P944ItemBinding&) = delete;

  [[nodiscard]] std::optional<std::string_view> FindName(std::int32_t id) const {
    const auto* fact = FindSource(id);
    return fact && ProjectId(*fact) ? std::optional(fact->name) : std::nullopt;
  }

  [[nodiscard]] bool ContainsName(std::string_view name) const {
    const auto* fact = FindFact(name);
    return fact && ProjectId(*fact).has_value();
  }

  [[nodiscard]] std::optional<std::int16_t> TargetId(std::int32_t id) const {
    const auto* fact = FindSource(id);
    return fact ? ProjectId(*fact) : std::nullopt;
  }

  [[nodiscard]] const detail::P944ItemIdentity* FindIncoming(std::int16_t id) const {
    if (protocol_ == 944) return FindSource(id);
    if (delta_) {
      for (const auto& range : delta_->changedItemIds) {
        const auto offset = static_cast<int>(id) - range.firstTargetId;
        if (offset < 0 || offset > range.lastBaseId - range.firstBaseId) continue;
        const auto* fact = FindById<&detail::P944ItemIdentity::target_id>(range.firstBaseId + offset);
        if (fact && ProjectId(*fact) == id) return fact;
      }
    }
    const auto* fact = FindById<&detail::P944ItemIdentity::target_id>(id);
    return fact && ProjectId(*fact) == id ? fact : nullptr;
  }

  [[nodiscard]] std::size_t size() const { return size_; }
  [[nodiscard]] int protocol() const { return protocol_; }
  [[nodiscard]] Legacy924Or944 target() const {
    return protocol_ == 944 ? Legacy924Or944::P944 : Legacy924Or944::P924;
  }

 private:
  template <typename Digest>
  friend P944RegistryStatus PrepareP944ItemRegistryWithDigest(
      std::string_view, Digest&&, P944PreparedItemRegistry&, Legacy924Or944, int);

  [[nodiscard]] static const detail::P944ItemIdentity* FindFact(std::string_view name) {
    const auto& facts = detail::kP944Items;
    const auto found = std::lower_bound(facts.begin(), facts.end(), name,
        [](const auto& fact, std::string_view key) { return fact.name < key; });
    return found != facts.end() && found->name == name ? &*found : nullptr;
  }

  template <auto Id>
  [[nodiscard]] static const detail::P944ItemIdentity* FindById(std::int32_t id) {
    // Keep two shared indexes for the source and the 924 reference. The 1.21
    // variants need only an overlay pointer and do not expand indexes per client.
    static const auto index = [] {
      std::array<const detail::P944ItemIdentity*, detail::kP944Items.size()> rows{};
      std::transform(detail::kP944Items.begin(), detail::kP944Items.end(), rows.begin(),
          [](const auto& fact) { return &fact; });
      std::sort(rows.begin(), rows.end(), [](auto left, auto right) { return left->*Id < right->*Id; });
      return rows;
    }();
    const auto found = std::lower_bound(index.begin(), index.end(), id,
        [](auto fact, std::int32_t key) { return fact->*Id < key; });
    return found != index.end() && (*found)->*Id == id ? *found : nullptr;
  }

  [[nodiscard]] static const detail::P944ItemIdentity* FindSource(std::int32_t id) {
    return FindById<&detail::P944ItemIdentity::source_id>(id);
  }

  [[nodiscard]] std::optional<std::int16_t> ProjectId(const detail::P944ItemIdentity& fact) const {
    return detail::ProjectLegacyItemId(fact, protocol_, delta_);
  }

  explicit P944ItemBinding(int protocol, const detail::P121RegistryDelta* delta)
      : protocol_(protocol), delta_(delta),
        size_(std::count_if(detail::kP944Items.begin(), detail::kP944Items.end(),
            [&](const auto& fact) { return ProjectId(fact).has_value(); })) {}

  int protocol_;
  const detail::P121RegistryDelta* delta_;
  std::size_t size_;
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

// These edits apply to reviewed vanilla definitions. The caller first pins the
// complete native registry, so custom item schemas never reach these rules.
[[nodiscard]] inline bool ConvertP944ItemComponents(
    std::string_view name, std::string_view body, std::string& output, int protocol, int source = 2225) {
  const auto apple = name == "minecraft:apple";
  const auto spear = name.ends_with("_spear");
  const auto windCharge = name == "minecraft:wind_charge";
  const auto hiddenProperty =
      (apple || windCharge || name == "minecraft:breeze_rod" || name == "minecraft:bundle" ||
       name.ends_with("_bundle") || name == "minecraft:trial_key" || name == "minecraft:ominous_trial_key");
  const auto removeHidden = protocol <= 827 && hiddenProperty;
  const auto addHidden = source == 819 && protocol > 827 && hiddenProperty;
  const auto removeCooldownType = protocol <= 860 && windCharge;
  if (!apple && !spear && !removeHidden && !addHidden && !removeCooldownType) {
    output.assign(body);
    return true;
  }
  StartGameCursor cursor(body);
  NetworkNbtValueView root;
  if (!ReadNetworkNbtCompoundView(cursor, body, root) || !cursor.finished()) return false;
  const auto components = FindP944ComponentField(root, "components");
  if (!components) return false;

  struct Patch { std::size_t offset; std::size_t size; std::string replacement; };
  std::vector<Patch> patches;
  auto patch = [&](std::string_view encoded, std::string replacement) {
    patches.push_back({static_cast<std::size_t>(encoded.data() - body.data()),
                       encoded.size(), std::move(replacement)});
  };
  auto named_tag = [](std::string& destination, std::uint8_t type, std::string_view tag_name) {
    destination.push_back(static_cast<char>(type));
    wire::appendVarUInt32(destination, static_cast<std::uint32_t>(tag_name.size()));
    destination.append(tag_name);
  };
  auto string_is = [](const auto& field, std::string_view expected) {
    if (field.value.type != 8) return false;
    StartGameCursor value(field.value.payload);
    return ReadNetworkNbtString(value, field.value.payload) == expected && value.finished();
  };
  if (addHidden) {
    const auto properties = FindP944ComponentField(components->value, "item_properties");
    if (!properties || properties->value.type != 10 ||
        FindP944ComponentField(properties->value, "hidden_in_commands")) return false;
    const auto next = FindP944ComponentField(properties->value, "liquid_clipped");
    if (!next) return false;
    std::string field;
    named_tag(field, 1, "hidden_in_commands");
    field.push_back(2);
    patch(next->encoded.substr(0, 0), std::move(field));
  }
  if (removeHidden) {
    const auto properties = FindP944ComponentField(components->value, "item_properties");
    if (!properties || properties->value.type != 10) return false;
    if (const auto flag = FindP944ComponentField(properties->value, "hidden_in_commands")) {
      if (flag->value.type != 1) return false;
      patch(flag->encoded, {});
    }
    // Before 1.21.80 a bundle declares only its closed texture. Later
    // registries supply separate front and back textures for the open UI.
    if ((protocol == 776 || protocol == 786) && (name == "minecraft:bundle" || name.ends_with("_bundle"))) {
      const auto icon = FindP944ComponentField(properties->value, "minecraft:icon");
      if (!icon) return false;
      const auto textures = FindP944ComponentField(icon->value, "textures");
      if (!textures) return false;
      for (auto key : {"bundle_open_front", "bundle_open_back"}) {
        const auto side = FindP944ComponentField(textures->value, key);
        if (!side || side->value.type != 8) return false;
        patch(side->encoded, {});
      }
    }
  }
  if (source == 819 && windCharge && protocol > 860) {
    const auto cooldown = FindP944ComponentField(components->value, "minecraft:cooldown");
    if (!cooldown || cooldown->value.type != 10 || FindP944ComponentField(cooldown->value, "type")) return false;
    std::string field;
    named_tag(field, 8, "type");
    field.append("\x03use");
    patch(cooldown->value.payload.substr(cooldown->value.payload.size() - 1, 0), std::move(field));
  }
  if (removeCooldownType) {
    const auto cooldown = FindP944ComponentField(components->value, "minecraft:cooldown");
    if (!cooldown || cooldown->value.type != 10) return false;
    if (const auto type = FindP944ComponentField(cooldown->value, "type")) {
      if (!string_is(*type, "use")) return false;
      patch(type->encoded, {});
    }
  }
  const auto modifiers = FindP944ComponentField(components->value, "minecraft:use_modifiers");
  if (apple || spear) {
    if (!modifiers) return false;
    const auto start_using = FindP944ComponentField(modifiers->value, "start_using");
    if (source >= 1001) {
      if (!start_using || !string_is(*start_using, "always")) return false;
      if (protocol < 1001) patch(start_using->encoded, {});
    } else {
      if (start_using) return false;
      if (protocol >= 1001) {
        const auto duration = FindP944ComponentField(modifiers->value, "use_duration");
        if (!duration) return false;
        std::string field;
        named_tag(field, 8, "start_using");
        field.append("\x06" "always");
        patch(duration->encoded.substr(0, 0), std::move(field));
      }
    }
    if (source == 819 && apple && protocol > 844) {
      const auto next = FindP944ComponentField(modifiers->value, "movement_modifier");
      if (!next || FindP944ComponentField(modifiers->value, "emit_vibrations")) return false;
      std::string field;
      named_tag(field, 1, "emit_vibrations");
      field.push_back(1);
      patch(next->encoded.substr(0, 0), std::move(field));
    }
    if (apple && protocol <= 844) {
      if (const auto emit = FindP944ComponentField(modifiers->value, "emit_vibrations")) {
        if (emit->value.type != 1) return false;
        patch(emit->encoded, {});
      }
    }
  }
  if (spear) {
    if ((source >= 2168) != (protocol >= 2168)) {
      const auto repairable = FindP944ComponentField(components->value, "minecraft:repairable");
      if (!repairable) return false;
      const auto repairs = FindP944ComponentField(repairable->value, "repair_items");
      unsigned count = 0;
      if (!repairs || !VisitNetworkNbtList(repairs->value, [&](NetworkNbtValueView repair) {
            const auto amount = FindP944ComponentField(repair, "repair_amount");
            if (!amount) return false;
            std::string replacement;
            if (protocol < 2168) {
              if (amount->value.type != 8) return false;
              named_tag(replacement, 10, "repair_amount");
              named_tag(replacement, 8, "expression");
              replacement.append(amount->value.payload);
              named_tag(replacement, 2, "version");
              replacement.append("\x0d\0\0", 3);  // LE short 13 and compound end.
            } else {
              const auto expression = FindP944ComponentField(amount->value, "expression");
              const auto version = FindP944ComponentField(amount->value, "version");
              if (!expression || expression->value.type != 8 || !version || version->value.type != 2 ||
                  version->value.payload != std::string_view("\x0d\0", 2)) return false;
              named_tag(replacement, 8, "repair_amount");
              replacement.append(expression->value.payload);
            }
            patch(amount->encoded, std::move(replacement));
            ++count;
            return true;
          }) || count != 2) return false;
    }
    if ((protocol == 898) != (source == 898)) {
      static constexpr std::pair<std::string_view, unsigned> knockbackDurations[] = {
          {"minecraft:copper_spear", 100}, {"minecraft:diamond_spear", 80},
          {"minecraft:golden_spear", 110}, {"minecraft:iron_spear", 90},
          {"minecraft:netherite_spear", 70}, {"minecraft:stone_spear", 110},
          {"minecraft:wooden_spear", 120}};
      const auto duration = std::ranges::find_if(knockbackDurations, [name](const auto& row) {
        return row.first == name;
      });
      if (std::ranges::end(knockbackDurations) == duration) return false;
      const auto damage = FindP944ComponentField(components->value, "minecraft:damage");
      const auto amount = damage ? FindP944ComponentField(damage->value, "value") : std::nullopt;
      const auto width = source == 898 ? 1U : 2U;
      if (!amount || amount->value.type != width || amount->value.payload.size() != width ||
          (width == 2 && amount->value.payload[1] != 0) ||
          static_cast<unsigned char>(amount->value.payload[0]) > 127) return false;
      std::string damageValue;
      named_tag(damageValue, protocol == 898 ? 1 : 2, "value");
      damageValue.push_back(amount->value.payload[0]);
      if (protocol != 898) damageValue.push_back(0);
      patch(amount->encoded, std::move(damageValue));
      const auto weapon = FindP944ComponentField(components->value, "minecraft:kinetic_weapon");
      const auto kinetic = weapon ? FindP944ComponentField(weapon->value, "minecraft:kinetic_weapon") : std::nullopt;
      const auto knockback = kinetic ? FindP944ComponentField(kinetic->value, "knockback_conditions") : std::nullopt;
      const auto max = knockback ? FindP944ComponentField(knockback->value, "max_duration") : std::nullopt;
      if (!max || max->value.type != 2) return false;
      if (source >= 975) patch(max->value.payload, std::string{static_cast<char>(duration->second), '\0'});
      if (name != "minecraft:wooden_spear") {
        const auto sounds = FindP944ComponentField(components->value, "minecraft:swing_sounds");
        if (!sounds) return false;
        const auto replace_sound = [&](const auto& parent, std::string_view key, std::string_view suffix) {
          const auto field = FindP944ComponentField(parent.value, key);
          const auto material = std::string("item.") + std::string(name.substr(10)) + std::string(suffix);
          const auto generic = std::string("item.spear") + std::string(suffix);
          const auto& original = source == 898 ? generic : material;
          if (!field || !string_is(*field, original)) return false;
          const auto& target = protocol == 898 ? generic : material;
          std::string replacement;
          wire::appendVarUInt32(replacement, static_cast<std::uint32_t>(target.size()));
          replacement.append(target);
          patch(field->value.payload, std::move(replacement));
          return true;
        };
        if (!replace_sound(*sounds, "attack_hit", ".attack_hit") ||
            !replace_sound(*sounds, "attack_miss", ".attack_miss") ||
            !replace_sound(*modifiers, "start_sound", ".use")) return false;
      }
    }
  }
  std::sort(patches.begin(), patches.end(),
      [](const auto& left, const auto& right) { return left.offset > right.offset; });
  std::string converted(body);
  for (const auto& edit : patches) converted.replace(edit.offset, edit.size, edit.replacement);
  output.swap(converted);
  return true;
}

// The permutation describes only the 2225 input. Verify the reconstructed
// bytes before any protocol-specific filtering, ID mapping or NBT edits.
template <typename Digest>
[[nodiscard]] inline ItemRegistryStatus ReadPinnedLegacyRegistry(
    std::string_view source, Digest&& sha256,
    std::vector<P2225ItemRegistryEntryView>& output) {
  std::vector<P2225ItemRegistryEntryView> entries;
  const auto status = ReadP2225ItemRegistry(source, entries);
  if (status != ItemRegistryStatus::Converted) return status;
  if (source.size() != kP819AlternateNativeRegistryBytes ||
      entries.size() != kP819AlternateRecordInCanonicalOrder.size()) return ItemRegistryStatus::Unsupported;
  const auto digest = sha256(source);
  if (digest == kP944NativeItemRegistrySha256) {
    output.swap(entries);
    return ItemRegistryStatus::Converted;
  }
  if (digest != kP819AlternateNativeRegistrySha256) return ItemRegistryStatus::Unsupported;
  std::string canonical;
  canonical.reserve(source.size());
  wire::appendVarUInt32(canonical, static_cast<std::uint32_t>(entries.size()));
  std::vector<P2225ItemRegistryEntryView> ordered;
  ordered.reserve(entries.size());
  for (const auto index : kP819AlternateRecordInCanonicalOrder) {
    const auto& entry = entries[index];
    canonical.append(entry.raw_entry);
    ordered.push_back(entry);
  }
  if (canonical.size() != source.size() || sha256(canonical) != kP944NativeItemRegistrySha256)
    return ItemRegistryStatus::Unsupported;
  output.swap(ordered);
  return ItemRegistryStatus::Converted;
}

}  // namespace detail

template <typename Digest>
[[nodiscard]] inline P944RegistryStatus PrepareP944ItemRegistryWithDigest(
    std::string_view body, Digest&& sha256, P944PreparedItemRegistry& output,
    Legacy924Or944 target, int requestedProtocol) {
  std::vector<detail::P2225ItemRegistryEntryView> entries;
  const auto status = detail::ReadPinnedLegacyRegistry(body, sha256, entries);
  if (status != P944RegistryStatus::Converted) return status;

  const int layoutProtocol = target == Legacy924Or944::P924 ? 924 : 944;
  const int targetProtocol = requestedProtocol != 0 ? requestedProtocol : layoutProtocol;
  const auto* delta = detail::FindP121RegistryDelta(targetProtocol);
  if (targetProtocol != layoutProtocol && !(layoutProtocol == 924 && delta))
    return P944RegistryStatus::Unsupported;
  std::shared_ptr<const P944ItemBinding> binding(new P944ItemBinding(targetProtocol, delta));
  std::string converted;
  converted.reserve(body.size());
  wire::appendVarUInt32(converted, static_cast<std::uint32_t>(binding->size()));
  std::bitset<65536> advertisedIds;
  std::size_t count = 0;
  for (const auto& entry : entries) {
    const auto* fact = binding->FindFact(entry.name);
    if (!fact) continue;
    const auto targetId = binding->ProjectId(*fact);
    if (!targetId) continue;
    if (fact->source_id != entry.item_id) return P944RegistryStatus::Unsupported;
    const auto bits = std::bit_cast<std::uint16_t>(*targetId);
    if (bits == 0 || advertisedIds.test(bits)) return P944RegistryStatus::Unsupported;
    advertisedIds.set(bits);
    std::string components;
    if (!detail::ConvertP944ItemComponents(entry.name, entry.raw_nbt, components, targetProtocol))
      return P944RegistryStatus::Unsupported;
    const auto prefix = entry.raw_entry.substr(0, entry.raw_entry.size() - entry.raw_nbt.size());
    if (prefix.size() + components.size() > kP2168ItemRegistryBodyBudget - converted.size())
      return P944RegistryStatus::TooLarge;
    if (target == Legacy924Or944::P924) {
      // The legacy registry encodes a fixed LE16 item ID after the name string.
      const auto idOffset = static_cast<std::size_t>(entry.name.data() - prefix.data()) + entry.name.size();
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

[[nodiscard]] inline P944RegistryStatus PrepareP944ItemRegistry(
    std::string_view body, P944RegistrySha256 sha256, P944PreparedItemRegistry& output,
    Legacy924Or944 target, int requestedProtocol) {
  const auto digest = [sha256](std::string_view data) -> std::optional<std::string> {
    if (!sha256) return std::nullopt;
    return sha256(data);
  };
  return PrepareP944ItemRegistryWithDigest(body, digest, output, target, requestedProtocol);
}

namespace detail {
inline constexpr BlockProjectionIndex kP944BlockProjectionIndex{kP944BlockProjectionRows};
}  // namespace detail

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225BlockToP944(std::uint32_t id) {
  return ProjectBlockNetworkId(detail::kP944BlockProjectionIndex, id);
}

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP944(std::uint32_t id) {
  if (auto target = ProjectTerrainBlock(detail::kP944BlockProjectionIndex, detail::kP944TerrainAliases, id))
    return target;
  // The pinned residual states are sulfur/cinnabar. Unknown source IDs are
  // still rejected, and this display substitution never enters item encoding.
  if (FindBlockProjectionRow(detail::kP944BlockProjectionIndex, id)) return 0x80310e21U;
  return std::nullopt;
}

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225BlockToP924(std::uint32_t id) {
  return P924BlockId(ProjectP2225BlockToP944(id));
}

[[nodiscard]] inline std::optional<std::uint32_t> FindP685State(
    std::span<const detail::P121BlockStateChange> states, std::uint32_t id) {
  const auto it = std::ranges::lower_bound(states, id, {}, &detail::P121BlockStateChange::baseHash);
  if (it != states.end() && it->baseHash == id) return it->targetHash;
  return std::nullopt;
}

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225BlockWithP121Delta(
    std::uint32_t id, const detail::P121RegistryDelta& delta) {
  const auto* row = FindBlockProjectionRow(detail::kP944BlockProjectionIndex, id);
  if (!row) return std::nullopt;
  // Before 712, some block names were represented by properties of older
  // names. Prefer exact equivalents over the terrain display aliases.
  const auto renamed = std::ranges::lower_bound(
      delta.renamedBlockStates, row->sourceHash, {}, &detail::P121BlockStateChange::baseHash);
  if (renamed != delta.renamedBlockStates.end() && renamed->baseHash == row->sourceHash)
    return renamed->targetHash;
  if (std::binary_search(delta.addedBlocks.begin(), delta.addedBlocks.end(), row->sourceHash))
    return row->sourceHash;
  if (row->target > std::numeric_limits<std::uint32_t>::max()) return std::nullopt;
  const auto projected = P924BlockId(static_cast<std::uint32_t>(row->target));
  if (projected && !std::binary_search(delta.removedBlocks.begin(), delta.removedBlocks.end(), *projected))
    return projected;
  if (delta.protocol <= 766) {
    // Door and gate directions still use the older schema, but 729 already split walls.
    if (auto old = FindP685State(detail::kP685Exact, id);
        old && std::binary_search(delta.addedBlocks.begin(), delta.addedBlocks.end(), *old)) return old;
  }
  return std::nullopt;
}

template <int Protocol>
[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225BlockToP121(std::uint32_t id) {
  constexpr auto* delta = detail::FindP121RegistryDelta(Protocol);
  static_assert(delta != nullptr);
  return ProjectP2225BlockWithP121Delta(id, *delta);
}

using P944BlockProjector = decltype(&ProjectP2225BlockToP944);

[[nodiscard]] constexpr P944BlockProjector SelectLegacyBlockProjector(int protocol) {
  switch (protocol) {
    case 944: return ProjectP2225BlockToP944;
    case 685: case 686: return ProjectP2225BlockToP121<685>;
    case 712: return ProjectP2225BlockToP121<712>;
    case 729: return ProjectP2225BlockToP121<729>;
    case 748: return ProjectP2225BlockToP121<748>;
    case 766: return ProjectP2225BlockToP121<766>;
    case 776: return ProjectP2225BlockToP121<776>;
    case 786: return ProjectP2225BlockToP121<786>;
    case 800: case 818: case 819: return ProjectP2225BlockToP121<800>;
    case 827: return ProjectP2225BlockToP121<827>;
    default: return ProjectP2225BlockToP924;
  }
}

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP924(std::uint32_t id) {
  auto projected = ProjectP2225TerrainToP944(id);
  // An unavailable plant has no collision; limit the air substitution to display.
  return projected == detail::kBlockIntroducedIn944 ? ProjectP2225TerrainToP944(0xdbf44120U) : projected;
}

[[nodiscard]] inline std::optional<std::uint32_t> ProjectP2225TerrainToP121(
    std::uint32_t id, const detail::P121RegistryDelta& delta) {
  if (auto exact = ProjectP2225BlockWithP121Delta(id, delta)) return exact;
  const auto projected = ProjectP2225TerrainToP924(id);
  if (!projected) return std::nullopt;
  const auto hasState = [&](std::uint32_t hash) {
    return !std::binary_search(delta.removedBlocks.begin(), delta.removedBlocks.end(), hash);
  };
  // Apply display aliases only after exact projection has failed.
  constexpr std::uint32_t placeholder = 0x80310e21U;
  // Preserve existing non-stone aliases, including colour-matched slabs.
  if (*projected != placeholder && hasState(*projected)) return projected;
  if (delta.protocol <= 766) {
    if (auto alias = FindP685State(detail::kP685Display, id)) {
      // A 685-only hash will never appear in the list of removals from the base palette.
      constexpr auto added685 = detail::FindP121RegistryDelta(685)->addedBlocks;
      if (std::binary_search(added685.begin(), added685.end(), *alias)
              ? std::binary_search(delta.addedBlocks.begin(), delta.addedBlocks.end(), *alias)
              : hasState(*alias)) return alias;
    }
  }
  return hasState(placeholder) ? std::optional(placeholder) : std::nullopt;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P944_REGISTRY_H_
