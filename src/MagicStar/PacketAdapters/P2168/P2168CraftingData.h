#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_CRAFTING_DATA_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_CRAFTING_DATA_H_

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"
#include "MagicStar/PacketAdapters/P2168/P2168CatalogItems.h"
#include "MagicStar/PacketAdapters/P2225/P2225CraftingDataReader.h"

namespace magicstar::packet_adapters {

class P2168RecipeCatalog {
 public:
  [[nodiscard]] bool Contains(std::string_view name) const {
    return names_.contains(name);
  }

  [[nodiscard]] bool Insert(std::string_view name) {
    if (name.empty() || Contains(name)) return true;
    // Bound retained state across repeated append packets as well as one body.
    if (names_.size() >= 65536 ||
        name.size() > kP2225InventoryBodyBudget - name_bytes_) {
      return false;
    }
    names_.emplace(name);
    name_bytes_ += name.size();
    return true;
  }

  [[nodiscard]] bool Append(const P2168RecipeCatalog& additions) {
    for (const auto& name : additions.names_) {
      if (!Insert(name)) return false;
    }
    return true;
  }

 private:
  std::set<std::string, std::less<>> names_;
  std::size_t name_bytes_ = 0;
};

struct P2168CraftingDataDiagnostics {
  // Family order is shaped, shapeless, multi, fourth, chemistry shapeless,
  // chemistry shaped, smithing transform, smithing trim.
  std::array<std::uint32_t, 8> source_family_counts{};
  std::array<std::uint32_t, 8> retained_family_counts{};
  std::array<std::uint32_t, 8> filtered_family_counts{};
  std::uint32_t source_recipe_count = 0;
  std::uint32_t retained_recipe_count = 0;
  std::uint32_t filtered_recipe_count = 0;
  // Counts only names in retained recipes, including unlock ingredients.
  std::uint32_t normalized_name_count = 0;
  std::uint32_t source_potion_count = 0;
  std::uint32_t retained_potion_count = 0;
  std::uint32_t filtered_potion_count = 0;
  std::uint32_t source_container_count = 0;
  std::uint32_t retained_container_count = 0;
  std::uint32_t filtered_container_count = 0;
  std::uint32_t source_reducer_count = 0;
  std::uint32_t retained_reducer_count = 0;
  std::uint32_t filtered_reducer_count = 0;
};

namespace detail {
class P2168CraftingDataWriter {
 public:
  explicit P2168CraftingDataWriter(const P2168ItemBinding& binding,
                                   P2168RecipeCatalog* additions)
      : binding_(binding), additions_(additions) {}

  void BeginFamily(std::uint32_t, std::uint32_t count, std::string_view) {
    FlushFamily();
    ++family_index_;
    diagnostics.source_family_counts[family_index_] = count;
    diagnostics.source_recipe_count += count;
    Account(count);
  }
  void BeginRecipe(std::uint32_t) {
    recipe_ = P2225InventoryWriter{};
    unavailable_ = false;
    normalized_names_ = 0;
    name_ = {};
  }
  void RecipeName(std::string_view name) { name_ = name; }
  void Raw(std::string_view bytes) { recipe_.append(bytes); }
  void Grid(std::int32_t, std::int32_t, std::string_view dimensions,
            std::uint32_t, std::string_view count) {
    Raw(dimensions);
    Raw(count);
  }
  void IngredientList(std::uint32_t, std::string_view bytes) { Raw(bytes); }
  void Outputs(std::uint32_t, std::string_view bytes) { Raw(bytes); }
  void Ingredient(const P2225IngredientView& ingredient) {
    if (ingredient.kind != P2225IngredientKind::Named) {
      Raw(ingredient.raw_bytes);
      return;
    }
    const auto resolved =
        ResolveP2168RecipeName(ingredient.value, ingredient.metadata, binding_);
    Observe(resolved.status);
    if (resolved.status != P2168CatalogReferenceStatus::Representable) return;
    if (resolved.name == ingredient.value) {
      Raw(ingredient.raw_bytes);
      return;
    }
    ++normalized_names_;
    recipe_.one();
    recipe_.var32(4);
    Raw("name");
    recipe_.var32(static_cast<std::uint32_t>(resolved.name.size()));
    Raw(resolved.name);
    const auto bits = static_cast<std::uint32_t>(ingredient.metadata);
    recipe_.var32((bits << 1) ^ (0U - (bits >> 31)));
    Raw(ingredient.count_bytes);
  }
  void Item(const P2225ItemView& item) {
    const auto status = ClassifyP2168CatalogItem(item, binding_);
    Observe(status);
    if (status != P2168CatalogReferenceStatus::Representable) return;
    const auto bytes = WriteP2168Item(item, binding_);
    if (bytes)
      Raw(*bytes);
    else
      unsupported = true;
  }
  void UnlockHeader(const P2225CraftingUnlockView& unlock) {
    Raw(unlock.present_bytes);
    Raw(unlock.context_bytes);
    Raw(unlock.has_ingredients_bytes);
  }
  bool EndRecipe() {
    if (unavailable_) {
      ++diagnostics.filtered_family_counts[family_index_];
      ++diagnostics.filtered_recipe_count;
    } else {
      if (additions_ && !additions_->Insert(name_)) too_large = true;
      AppendFinished(recipe_, family_);
      ++diagnostics.retained_family_counts[family_index_];
      ++diagnostics.retained_recipe_count;
      diagnostics.normalized_name_count += normalized_names_;
    }
    // Unknown references and overflows never hide malformed later fields.
    return true;
  }
  void BeginTail() { FlushFamily(); }
  void TailVector(unsigned fields, std::uint32_t count, std::string_view) {
    FlushTuples();
    tail_fields_ = fields;
    if (fields == 6)
      diagnostics.source_potion_count = count;
    else
      diagnostics.source_container_count = count;
    Account(count);
  }
  void TailTuple(unsigned fields, const std::array<std::int32_t, 6>& values,
                 std::string_view bytes) {
    bool unavailable = false;
    for (unsigned index = 0; index < fields; index += fields == 6 ? 2 : 1) {
      const auto status = ClassifyP2168CatalogItemId(values[index], binding_);
      if (status == P2168CatalogReferenceStatus::UnknownSource)
        unsupported = true;
      if (status == P2168CatalogReferenceStatus::KnownUnavailable)
        unavailable = true;
    }
    if (fields == 6) {
      if (unavailable)
        ++diagnostics.filtered_potion_count;
      else
        ++diagnostics.retained_potion_count;
    } else {
      if (unavailable)
        ++diagnostics.filtered_container_count;
      else
        ++diagnostics.retained_container_count;
    }
    if (!unavailable) tuples_.append(bytes);
  }
  void Reducers(std::uint32_t count, std::string_view) {
    FlushTuples();
    diagnostics.source_reducer_count = count;
    Account(count);
  }
  void ReducerInput(std::int32_t input, std::string_view input_bytes,
                    std::uint32_t count, std::string_view count_bytes) {
    FlushReducer();
    reducer_pending_ = true;
    reducer_unavailable_ = false;
    // Native getIdAux packs a signed item ID above the opaque low 16 aux bits.
    // Keep the original wire field so aux values and varint bytes survive.
    const auto item_bits =
        static_cast<std::uint16_t>(static_cast<std::uint32_t>(input) >> 16);
    ObserveReducer(ClassifyP2168CatalogItemId(
        std::bit_cast<std::int16_t>(item_bits), binding_));
    reducer_.append(input_bytes);
    reducer_.append(count_bytes);
    Account(count);
  }
  void ReducerOutput(std::int32_t id, std::int32_t, std::string_view bytes) {
    ObserveReducer(ClassifyP2168CatalogItemId(id, binding_));
    reducer_.append(bytes);
  }
  void Clear(bool clear, std::string_view bytes) {
    clears_catalog = clear;
    FlushReducer();
    output.var32(diagnostics.retained_reducer_count);
    AppendFinished(reducers_, output);
    output.append(bytes);
  }
  void EndTail(std::string_view) {}

  P2168CraftingDataDiagnostics diagnostics;
  P2225InventoryWriter output;
  bool unsupported = false;
  bool too_large = false;
  bool clears_catalog = false;

 private:
  void ObserveReducer(P2168CatalogReferenceStatus status) {
    if (status == P2168CatalogReferenceStatus::UnknownSource)
      unsupported = true;
    if (status == P2168CatalogReferenceStatus::KnownUnavailable)
      reducer_unavailable_ = true;
  }
  void FlushReducer() {
    if (!reducer_pending_) return;
    if (reducer_unavailable_) {
      ++diagnostics.filtered_reducer_count;
    } else {
      AppendFinished(reducer_, reducers_);
      ++diagnostics.retained_reducer_count;
    }
    reducer_ = P2225InventoryWriter{};
    reducer_pending_ = false;
  }
  void Observe(P2168CatalogReferenceStatus status) {
    if (status == P2168CatalogReferenceStatus::UnknownSource)
      unsupported = true;
    if (status == P2168CatalogReferenceStatus::KnownUnavailable)
      unavailable_ = true;
  }
  void Account(std::uint32_t count) {
    // A bounded cumulative work budget covers all families and tail vectors.
    element_count_ += count;
    if (element_count_ > kP2225InventoryBodyBudget) too_large = true;
  }
  void AppendFinished(P2225InventoryWriter& from,
                      P2225InventoryWriter& destination) {
    P2225InventoryCursor empty({});
    std::string bytes;
    if (from.finish(empty, false, bytes) ==
        P2225InventoryConversionStatus::TooLarge)
      too_large = true;
    else
      destination.append(bytes);
  }
  void FlushFamily() {
    if (family_index_ == static_cast<std::size_t>(-1)) return;
    output.var32(diagnostics.retained_family_counts[family_index_]);
    AppendFinished(family_, output);
    family_ = P2225InventoryWriter{};
  }
  void FlushTuples() {
    if (tail_fields_ == 0) return;
    output.var32(tail_fields_ == 6 ? diagnostics.retained_potion_count
                                   : diagnostics.retained_container_count);
    AppendFinished(tuples_, output);
    tuples_ = P2225InventoryWriter{};
    tail_fields_ = 0;
  }
  const P2168ItemBinding& binding_;
  P2168RecipeCatalog* additions_;
  std::string_view name_;
  P2225InventoryWriter recipe_;
  P2225InventoryWriter family_;
  P2225InventoryWriter tuples_;
  P2225InventoryWriter reducer_;
  P2225InventoryWriter reducers_;
  std::size_t family_index_ = static_cast<std::size_t>(-1);
  std::uint64_t element_count_ = 0;
  std::uint32_t normalized_names_ = 0;
  unsigned tail_fields_ = 0;
  bool unavailable_ = false;
  bool reducer_pending_ = false;
  bool reducer_unavailable_ = false;
};
}  // namespace detail

// Output and diagnostics are committed together after complete validation.
// All borrowed spans are consumed before returning to the shared reader.
[[nodiscard]] inline P2225InventoryConversionStatus
ConvertP2225CraftingDataToP2168(
    std::string_view body, const P2168ItemBinding& binding, std::string& output,
    P2168CraftingDataDiagnostics* diagnostics = nullptr,
    P2168RecipeCatalog* catalog = nullptr) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  P2168RecipeCatalog additions;
  detail::P2168CraftingDataWriter visitor(binding,
                                          catalog ? &additions : nullptr);
  const auto read = ReadP2225CraftingData(cursor, visitor);
  if (read == P2225CraftingReadStatus::Malformed) return Status::Malformed;
  if (read != P2225CraftingReadStatus::Complete) return Status::Unsupported;
  if (visitor.unsupported) return Status::Unsupported;
  if (visitor.too_large) return Status::TooLarge;
  if (catalog && !visitor.clears_catalog) {
    if (!additions.Append(*catalog)) return Status::TooLarge;
  }
  const auto status = visitor.output.finish(cursor, false, output);
  if (status == Status::Converted) {
    if (diagnostics) *diagnostics = visitor.diagnostics;
    if (catalog) *catalog = std::move(additions);
  }
  return status;
}

[[nodiscard]] inline P2225InventoryConversionStatus
ConvertP2225RecipeUnlocksToP2168(std::string_view body,
                                 const P2168RecipeCatalog& catalog,
                                 std::string& output) {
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
    if (catalog.Contains(name)) {
      names.append(cursor.since(start));
      ++retained;
    }
  }
  if (!cursor.finished()) return Status::Malformed;
  if (wire::little32(operation) > 4) return Status::Unsupported;
  std::string names_bytes;
  const auto names_status = names.finish(cursor, false, names_bytes);
  if (names_status != Status::Converted) return names_status;
  detail::P2225InventoryWriter writer;
  writer.append(operation);
  writer.var32(retained);
  writer.append(names_bytes);
  return writer.finish(cursor, false, output);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_CRAFTING_DATA_H_
