#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include "MagicStar/PacketAdapters/P975/P975Item.h"
#include "MagicStar/PacketAdapters/P975/P975ItemBinding.h"
#include "MagicStar/PacketAdapters/P2225/P2225CreativeContentReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225CraftingDataReader.h"

namespace magicstar::packet_adapters {
class P975RecipeCatalog {
 public:
  [[nodiscard]] bool Contains(std::string_view name) const { return names_.contains(name); }
  [[nodiscard]] bool Insert(std::string_view name) {
    if (name.empty() || Contains(name)) return true;
    if (names_.size() >= 65536 || name.size() > kP2225InventoryBodyBudget - name_bytes_) return false;
    names_.emplace(name);
    name_bytes_ += name.size();
    return true;
  }
  [[nodiscard]] bool Append(const P975RecipeCatalog& additions) {
    auto count = names_.size();
    auto bytes = name_bytes_;
    for (const auto& name : additions.names_) {
      if (Contains(name)) continue;
      if (count >= 65536 || name.size() > kP2225InventoryBodyBudget - bytes) return false;
      ++count; bytes += name.size();
    }
    names_.insert(additions.names_.begin(), additions.names_.end());
    name_bytes_ = bytes;
    return true;
  }
  [[nodiscard]] std::size_t retainedBytes() const {
    std::size_t bytes = sizeof(*this);
    // Allow for each tree node and its string allocation.
    for (const auto& name : names_) bytes += 128 + name.capacity();
    return bytes;
  }
 private:
  std::set<std::string, std::less<>> names_;
  std::size_t name_bytes_ = 0;
};

struct P975CatalogDiagnostics {
  std::uint32_t filtered_entries = 0;
  std::uint32_t filtered_group_icons = 0;
  std::uint32_t source_recipes = 0;
  std::uint32_t retained_recipes = 0;
  std::uint32_t filtered_recipes = 0;
  std::uint32_t filtered_absent_unlock = 0;
  std::uint32_t filtered_potions = 0;
  std::uint32_t filtered_containers = 0;
  std::uint32_t filtered_reducers = 0;
};
namespace detail {
enum class P975CatalogReference { Representable, KnownUnavailable, Unknown };
inline const P975ItemRegistryFact* P975CatalogName(std::string_view name) {
  auto found = std::lower_bound(kP975ItemRegistryFacts.begin(), kP975ItemRegistryFacts.end(), name,
      [](const auto& fact, auto key) { return fact.name < key; });
  return found != kP975ItemRegistryFacts.end() && found->name == name ? &*found : nullptr;
}
template <typename Binding>
inline P975CatalogReference P975CatalogId(std::int32_t id, const Binding& binding) {
  if (binding.TargetId(id)) return P975CatalogReference::Representable;
  if constexpr (requires { binding.KnowsHostId(id); })
    return binding.KnowsHostId(id) ? P975CatalogReference::KnownUnavailable : P975CatalogReference::Unknown;
  static const auto sorted = [] {
    std::array<const P975ItemRegistryFact*, kP975ItemRegistryFacts.size()> rows{};
    for (std::size_t i = 0; i < rows.size(); ++i) rows[i] = &kP975ItemRegistryFacts[i];
    std::sort(rows.begin(), rows.end(), [](auto a, auto b) { return a->source_id < b->source_id; });
    return rows;
  }();
  auto found = std::lower_bound(sorted.begin(), sorted.end(), id,
      [](auto fact, auto key) { return fact->source_id < key; });
  return found != sorted.end() && (*found)->source_id == id && id != 0
      ? P975CatalogReference::KnownUnavailable : P975CatalogReference::Unknown;
}
template <typename Binding, typename Projector>
inline P975CatalogReference P975CatalogItem(const P2225ItemView& item, const Binding& binding, Projector project) {
  auto status = item.item_id == 0 ? P975CatalogReference::Representable : P975CatalogId(item.item_id, binding);
  const auto block = std::bit_cast<std::uint32_t>(item.block_network_id);
  if (block && !project(block)) {
    if (!FindP975BlockProjectionRow(block)) return P975CatalogReference::Unknown;
    if (status != P975CatalogReference::Unknown) status = P975CatalogReference::KnownUnavailable;
  }
  return status;
}
inline const P975ItemRegistryFact* P975CatalogRecipeName(std::string_view name, std::int32_t metadata) {
  if (auto fact = P975CatalogName(name)) return fact;
  const auto separator = name.rfind(':');
  if (separator == std::string_view::npos || metadata < 0 || metadata == 32767) return nullptr;
  const auto suffix = name.substr(separator + 1);
  if (suffix.empty() || (suffix.size() > 1 && suffix.front() == '0') || suffix.front() < '0' || suffix.front() > '9') return nullptr;
  std::int32_t value = 0;
  const auto parsed = std::from_chars(suffix.data(), suffix.data() + suffix.size(), value);
  if (parsed.ec != std::errc{} || parsed.ptr != suffix.data() + suffix.size() || value != metadata) return nullptr;
  return P975CatalogName(name.substr(0, separator));
}
// v1.56.0 Writer.Item: signed ID, short air, count, metadata, signed block, opaque user data.
template <typename Binding, typename Projector>
inline void P975CatalogWriteItem(P2225InventoryWriter& writer, const P2225ItemView& item, const Binding& binding,
                                Projector project) {
  P975Signed32(writer, item.item_id == 0 ? 0 : binding.TargetId(item.item_id).value_or(0));
  if (item.item_id == 0) return;
  writer.append(item.count_and_metadata_bytes);
  const auto block = std::bit_cast<std::uint32_t>(item.block_network_id);
  P975Signed32(writer, std::bit_cast<std::int32_t>(block == 0 ? 0 : project(block).value_or(0)));
  writer.append(item.user_data_bytes);
}
inline void P975CatalogAppend(P2225InventoryWriter& from, P2225InventoryWriter& destination, bool& too_large) {
  P2225InventoryCursor empty({});
  std::string bytes;
  if (from.finish(empty, false, bytes) != P2225InventoryConversionStatus::Converted) too_large = true;
  else destination.append(bytes);
}
enum class CreativeCatalogLayout { Grouped, Flat };
template <typename Binding, typename Projector, CreativeCatalogLayout layout>
class P975CreativeWriter {
 public:
  P975CreativeWriter(const Binding& binding, Projector project) : binding_(binding), project_(project) {}
  void BeginGroups(std::uint32_t count, std::string_view bytes) {
    groups_ = count;
    if constexpr (layout == CreativeCatalogLayout::Grouped) output.append(bytes);
  }
  void BeginEntries(std::uint32_t, std::string_view) {}
  void Group(const P2225CreativeGroupView& group) {
    if constexpr (layout == CreativeCatalogLayout::Grouped) {
      if (group.category > 6) unsupported = true;
      output.append(group.category_bytes);
      output.append(std::string_view("\0\0\0", 3));
      output.append(group.name_bytes);
      const auto status = P975CatalogItem(group.icon, binding_, project_);
      if (status == P975CatalogReference::Unknown) unsupported = true;
      if (status != P975CatalogReference::Representable) {
        output.zero();
        ++diagnostics.filtered_group_icons;
      } else P975CatalogWriteItem(output, group.icon, binding_, project_);
    }
  }
  void Entry(const P2225CreativeEntryView& entry) {
    if (entry.group_index >= groups_) unsupported = true;
    const auto status = P975CatalogItem(entry.item, binding_, project_);
    if (status == P975CatalogReference::Unknown) unsupported = true;
    if (status != P975CatalogReference::Representable) { ++diagnostics.filtered_entries; return; }
    entries.append(entry.creative_network_id_bytes);
    P975CatalogWriteItem(entries, entry.item, binding_, project_);
    if constexpr (layout == CreativeCatalogLayout::Grouped) entries.append(entry.group_index_bytes);
    ++retained_entries;
  }
  P975CatalogDiagnostics diagnostics;
  P2225InventoryWriter output, entries;
  bool unsupported = false;
  std::uint32_t retained_entries = 0;
 private:
  const Binding& binding_;
  Projector project_;
  std::uint32_t groups_ = 0;
};
// Brewing and material-reducer tails have the same grammar on all five hosts.
// Both the grouped and the flat recipe writers use the same ID filtering.
template <typename Binding>
class RecipeTail {
 public:
  explicit RecipeTail(const Binding& binding) : binding_(binding) {}
  void BeginTail() {}
  void TailVector(unsigned fields, std::uint32_t, std::string_view) { FlushTuples(); tail_fields_ = fields; }
  void TailTuple(unsigned fields, const std::array<std::int32_t, 6>& values, std::string_view) {
    P2225InventoryWriter tuple;
    bool unavailable = false;
    for (unsigned i = 0; i < fields; ++i) {
      auto value = values[i];
      if (fields == 3 || i % 2 == 0) {
        const auto status = P975CatalogId(value, binding_);
        if (status == P975CatalogReference::Unknown) unsupported = true;
        if (status == P975CatalogReference::KnownUnavailable) unavailable = true;
        value = binding_.TargetId(value).value_or(0);
      }
      P975Signed32(tuple, value);
    }
    if (unavailable) {
      if (fields == 6) ++diagnostics.filtered_potions; else ++diagnostics.filtered_containers;
    } else { P975CatalogAppend(tuple, tuples_, too_large); ++retained_tuples_; }
  }
  void Reducers(std::uint32_t, std::string_view) { FlushTuples(); }
  void ReducerInput(std::int32_t input, std::string_view, std::uint32_t, std::string_view count_bytes) {
    FlushReducer(); reducer_pending_ = true; reducer_unavailable_ = false;
    const auto bits = std::bit_cast<std::uint32_t>(input);
    const auto id = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(bits >> 16));
    ObserveReducer(P975CatalogId(id, binding_));
    const auto mapped = static_cast<std::uint16_t>(binding_.TargetId(id).value_or(0));
    P975Signed32(reducer_, std::bit_cast<std::int32_t>((static_cast<std::uint32_t>(mapped) << 16) | (bits & 65535)));
    reducer_.append(count_bytes);
  }
  void ReducerOutput(std::int32_t id, std::int32_t count, std::string_view) {
    ObserveReducer(P975CatalogId(id, binding_));
    P975Signed32(reducer_, binding_.TargetId(id).value_or(0)); P975Signed32(reducer_, count);
  }
  void Clear(bool clear, std::string_view bytes) {
    clears_catalog = clear;
    FlushReducer(); tail.var32(retained_reducers_); P975CatalogAppend(reducers_, tail, too_large); tail.append(bytes);
  }
  void EndTail(std::string_view) {}
  P975CatalogDiagnostics diagnostics;
  P2225InventoryWriter tail;
  bool unsupported = false, too_large = false;
  bool clears_catalog = false;
 protected:
  const Binding& binding_;
 private:
  void ObserveReducer(P975CatalogReference status) {
    if (status == P975CatalogReference::Unknown) unsupported = true;
    if (status == P975CatalogReference::KnownUnavailable) reducer_unavailable_ = true;
  }
  void FlushTuples() {
    if (!tail_fields_) return;
    tail.var32(retained_tuples_); P975CatalogAppend(tuples_, tail, too_large);
    tuples_ = {}; retained_tuples_ = 0; tail_fields_ = 0;
  }
  void FlushReducer() {
    if (!reducer_pending_) return;
    if (reducer_unavailable_) ++diagnostics.filtered_reducers;
    else { P975CatalogAppend(reducer_, reducers_, too_large); ++retained_reducers_; }
    reducer_ = {}; reducer_pending_ = false;
  }
  P2225InventoryWriter tuples_, reducer_, reducers_;
  bool reducer_pending_ = false, reducer_unavailable_ = false;
  unsigned tail_fields_ = 0;
  std::uint32_t retained_tuples_ = 0, retained_reducers_ = 0;
};
template <typename Binding, typename Projector>
class P975CraftingWriter : public RecipeTail<Binding> {
  using RecipeTail<Binding>::binding_;
 public:
  using RecipeTail<Binding>::unsupported;
  using RecipeTail<Binding>::too_large;
  using RecipeTail<Binding>::diagnostics;
  P975CraftingWriter(const Binding& binding, Projector project, P975RecipeCatalog* additions)
      : RecipeTail<Binding>(binding), project_(project), additions_(additions) {}
  void BeginFamily(std::uint32_t, std::uint32_t count, std::string_view) { diagnostics.source_recipes += count; }
  void BeginRecipe(std::uint32_t tag) {
    recipe_ = {}; unavailable_ = false; absent_unlock_ = false; name_ = {};
    const auto protocol = EarlyProtocol();
    unlock_layout_ = tag == 5 && protocol && protocol <= 729
        ? UnlockLayout::Omitted : UnlockLayout::Standard;
    P975Signed32(recipe_, static_cast<std::int32_t>(tag));
  }
  void RecipeName(std::string_view name) {
    name_ = name;
    // 1.21.80 registers harness items, but the stock recipe book enables them only in 1.21.90.
    if (EarlyProtocol() == 800 && name.starts_with("harness_color_")) unavailable_ = true;
  }
  void Station(std::uint32_t tag, std::string_view station) {
    if (!EarlyProtocol()) return;
    // Legacy furnace recipes have a separate layout. A 2225 shapeless
    // entry for a cooking station cannot be published as a crafting recipe.
    if (tag == 8 || tag == 9) {
      if (station != "smithing_table") unavailable_ = true;
    } else if (station != "crafting_table" &&
               !(tag == 0 && (station == "stonecutter" || station == "cartography_table"))) {
      unavailable_ = true;
    }
  }
  void Raw(std::string_view bytes) { recipe_.append(bytes); }
  void Grid(std::int32_t, std::int32_t, std::string_view dimensions, std::uint32_t, std::string_view) { Raw(dimensions); }
  void IngredientList(std::uint32_t count, std::string_view) {
    if (unlock_layout_ != UnlockLayout::SkippingIngredients) recipe_.var32(count);
  }
  void Outputs(std::uint32_t count, std::string_view) { recipe_.var32(count); }
  void Ingredient(const P2225IngredientView& ingredient) {
    if (unlock_layout_ == UnlockLayout::SkippingIngredients) return;
    switch (ingredient.kind) {
    case P2225IngredientKind::Empty:
      if (ingredient.metadata != 32767) unsupported = true;
      recipe_.zero(); break;
    case P2225IngredientKind::Named: {
      const auto* fact = P975CatalogRecipeName(ingredient.value, ingredient.metadata);
      Observe(fact ? P975CatalogId(fact->source_id, binding_) : P975CatalogReference::Unknown);
      if (ingredient.metadata < -32768 || ingredient.metadata > 32767) unsupported = true;
      if (EarlyProtocol()) {
        if (!fact) break;
        const auto id = binding_.TargetId(fact->source_id);
        if (!id || !*id) { unavailable_ = true; break; }
        recipe_.one();
        P975Fixed16(recipe_, *id);
        P975Fixed16(recipe_, static_cast<std::int16_t>(ingredient.metadata));
        break;
      }
      recipe_.append(std::string_view("\4", 1));
      auto name = fact ? fact->name : ingredient.value;
      recipe_.var32(static_cast<std::uint32_t>(name.size())); Raw(name);
      P975Fixed16(recipe_, static_cast<std::int16_t>(ingredient.metadata));
      break;
    }
    case P2225IngredientKind::Molang:
      recipe_.append(std::string_view("\2", 1)); Raw(ingredient.value_bytes);
      if (ingredient.molang_version[1] != 0) unsupported = true;
      Raw(ingredient.molang_version.substr(0, 1)); break;
    case P2225IngredientKind::ItemTag:
      if (ingredient.metadata != 32767) unsupported = true;
      recipe_.append(std::string_view("\3", 1)); Raw(ingredient.value_bytes); break;
    }
    Raw(ingredient.count_bytes);
  }
  void Item(const P2225ItemView& item) {
    auto status = P975CatalogItem(item, binding_, project_); Observe(status);
    if (status == P975CatalogReference::Representable) P975CatalogWriteItem(recipe_, item, binding_, project_);
  }
  void UnlockHeader(const P2225CraftingUnlockView& unlock) {
    // Stock 685, 712 and 729 write the shulker dye recipe ID directly after priority.
    // The source reader still validates the entire 2225 unlock list.
    if (unlock_layout_ == UnlockLayout::Omitted) {
      unlock_layout_ = UnlockLayout::SkippingIngredients;
      return;
    }
    if (!unlock.present) absent_unlock_ = true;
    else { const auto context = static_cast<char>(unlock.context); recipe_.append(std::string_view(&context, 1)); }
  }
  bool EndRecipe() {
    if (absent_unlock_ || unavailable_) {
      ++diagnostics.filtered_recipes;
      if (absent_unlock_) ++diagnostics.filtered_absent_unlock;
    } else {
      if (additions_ && !additions_->Insert(name_)) too_large = true;
      P975CatalogAppend(recipe_, recipes, too_large); ++diagnostics.retained_recipes;
    }
    return true;
  }
  P2225InventoryWriter recipes;
 private:
  int EarlyProtocol() const {
    if constexpr (requires { binding_.protocol(); }) {
      const auto protocol = binding_.protocol();
      if (protocol >= 685 && protocol <= 860) return protocol;
    }
    return 0;
  }
  void Observe(P975CatalogReference status) {
    if (status == P975CatalogReference::Unknown) unsupported = true;
    if (status == P975CatalogReference::KnownUnavailable) unavailable_ = true;
  }
  Projector project_;
  P975RecipeCatalog* additions_;
  enum class UnlockLayout { Standard, Omitted, SkippingIngredients };
  UnlockLayout unlock_layout_ = UnlockLayout::Standard;
  std::string_view name_;
  P2225InventoryWriter recipe_;
  bool unavailable_ = false, absent_unlock_ = false;
};
template <CreativeCatalogLayout layout, typename Binding, typename Projector>
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225CreativeCatalogWithLayout(
    std::string_view body, const Binding& binding, std::string& output, Projector project,
    P975CatalogDiagnostics* diagnostics) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  P2225InventoryCursor cursor(body);
  P975CreativeWriter<Binding, Projector, layout> visitor(binding, project);
  if (!ReadP2225CreativeContent(cursor, visitor)) return Status::Malformed;
  if (visitor.unsupported) return Status::Unsupported;
  std::string entries;
  auto status = visitor.entries.finish(cursor, false, entries);
  if (status != Status::Converted) return status;
  visitor.output.var32(visitor.retained_entries); visitor.output.append(entries);
  status = visitor.output.finish(cursor, false, output);
  if (status == Status::Converted && diagnostics) *diagnostics = visitor.diagnostics;
  return status;
}
}  // namespace detail

template <typename Binding, typename Projector>
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225CreativeCatalog(
    std::string_view body, const Binding& binding, std::string& output, Projector project,
    P975CatalogDiagnostics* diagnostics = nullptr) {
  return detail::ConvertP2225CreativeCatalogWithLayout<detail::CreativeCatalogLayout::Grouped>(
      body, binding, output, project, diagnostics);
}

template <typename Binding, typename Projector>
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225CreativeCatalogToEarlyP121(
    std::string_view body, const Binding& binding, std::string& output, Projector project,
    P975CatalogDiagnostics* diagnostics = nullptr) {
  return detail::ConvertP2225CreativeCatalogWithLayout<detail::CreativeCatalogLayout::Flat>(
      body, binding, output, project, diagnostics);
}

template <typename Binding, typename Projector>
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225CraftingCatalog(
    std::string_view body, const Binding& binding, std::string& output, Projector project,
    P975CatalogDiagnostics* diagnostics = nullptr, P975RecipeCatalog* catalog = nullptr) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  P975RecipeCatalog additions;
  detail::P975CraftingWriter visitor(binding, project, catalog ? &additions : nullptr);
  const auto read = ReadP2225CraftingData(cursor, visitor);
  if (read == P2225CraftingReadStatus::Malformed) return Status::Malformed;
  if (read != P2225CraftingReadStatus::Complete || visitor.unsupported) return Status::Unsupported;
  if (visitor.too_large) return Status::TooLarge;
  if (catalog && !visitor.clears_catalog && !additions.Append(*catalog)) return Status::TooLarge;
  detail::P2225InventoryWriter writer;
  writer.var32(visitor.diagnostics.retained_recipes);
  bool too_large = false;
  detail::P975CatalogAppend(visitor.recipes, writer, too_large);
  detail::P975CatalogAppend(visitor.tail, writer, too_large);
  if (too_large) return Status::TooLarge;
  const auto status = writer.finish(cursor, false, output);
  if (diagnostics) *diagnostics = visitor.diagnostics;
  if (status == Status::Converted) {
    if (catalog) *catalog = std::move(additions);
  }
  return status;
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225CreativeContentToP975(
    std::string_view body, const P975ItemBinding& binding, std::string& output,
    P975CatalogDiagnostics* diagnostics = nullptr) {
    return ConvertP2225CreativeCatalog(body, binding, output, ProjectP2225BlockNetworkIdToP975, diagnostics);
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225CraftingDataToP975(
    std::string_view body, const P975ItemBinding& binding, std::string& output,
    P975CatalogDiagnostics* diagnostics = nullptr, P975RecipeCatalog* catalog = nullptr) {
    return ConvertP2225CraftingCatalog(body, binding, output, ProjectP2225BlockNetworkIdToP975, diagnostics, catalog);
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225RecipeUnlocksToP975(
    std::string_view body, const P975RecipeCatalog& catalog, std::string& output) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  const auto operation = cursor.take(4);
  const auto count = cursor.var32();
  if (!cursor.countFits(count, 1)) return Status::Malformed;
  detail::P2225InventoryWriter names;
  std::uint32_t retained = 0;
  for (std::uint32_t i = 0; i < count; ++i) {
    const auto start = cursor.offset();
    const auto name = cursor.slice();
    if (!cursor.valid()) return Status::Malformed;
    if (catalog.Contains(name)) { names.append(cursor.since(start)); ++retained; }
  }
  if (!cursor.finished()) return Status::Malformed;
  if (wire::little32(operation) > 4) return Status::Unsupported;
  std::string name_bytes;
  const auto status = names.finish(cursor, false, name_bytes);
  if (status != Status::Converted) return status;
  detail::P2225InventoryWriter writer;
  writer.append(operation); writer.var32(retained); writer.append(name_bytes);
  return writer.finish(cursor, false, output);
}
}  // namespace magicstar::packet_adapters
