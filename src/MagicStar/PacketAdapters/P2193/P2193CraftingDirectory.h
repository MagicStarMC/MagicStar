#ifndef MAGICSTAR_PACKET_ADAPTERS_P2193_CRAFTING_DIRECTORY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2193_CRAFTING_DIRECTORY_H_

#include <array>
#include <bit>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "MagicStar/PacketAdapters/P2193/P2193CreativeCatalog.h"
#include "MagicStar/PacketAdapters/P2225/P2225CraftingDataReader.h"

namespace magicstar::packet_adapters {

namespace detail {
class P2193CraftingDirectoryWriter;
}

class P2193RecipeCatalog {
 public:
  [[nodiscard]] bool Contains(std::string_view name) const {
    return names_.contains(name);
  }

 private:
  friend class detail::P2193CraftingDirectoryWriter;
  std::set<std::string, std::less<>> names_;
  std::size_t name_bytes_ = 0;
};

namespace detail {

class P2193CraftingDirectoryWriter {
 public:
  explicit P2193CraftingDirectoryWriter(const P2193ItemBinding& binding) : binding_(binding) {}

  void BeginFamily(std::uint32_t, std::uint32_t, std::string_view) { FlushRows(); }
  void BeginRecipe(std::uint32_t) { BeginRow(); }
  void RecipeName(std::string_view name) { name_ = name; }
  void Raw(std::string_view bytes) { row_.append(bytes); }
  void Grid(std::int32_t, std::int32_t, std::string_view dimensions,
            std::uint32_t, std::string_view count) {
    Raw(dimensions);
    Raw(count);
  }
  void Outputs(std::uint32_t, std::string_view count) { Raw(count); }

  void UnlockHeader(const P2225CraftingUnlockView& unlock) {
    Raw(unlock.present_bytes);
    Raw(unlock.context_bytes);
    Raw(unlock.has_ingredients_bytes);
    next_unlock_list_ = unlock.has_ingredients;
  }
  void IngredientList(std::uint32_t count, std::string_view bytes) {
    if (!std::exchange(next_unlock_list_, false) || count == 0) {
      Raw(bytes);
      return;
    }
    unlock_remaining_ = count;
    unlock_count_ = 0;
  }
  void Ingredient(const P2225IngredientView& ingredient) {
    if (unlock_remaining_ == 0) {
      if (!WriteIngredient(ingredient, row_)) omit_row_ = true;
      return;
    }

    // Unlock ingredients are alternatives. A newer potion can be removed
    // here while leaving the recipe and its source network ID intact.
    if (WriteIngredient(ingredient, unlock_)) ++unlock_count_;
    if (--unlock_remaining_ == 0) {
      if (unlock_count_ == 0) omit_row_ = true;
      row_.var32(unlock_count_);
      AppendFinished(unlock_, row_);
    }
  }
  void Item(const P2225ItemView& item) {
    const auto block = std::bit_cast<std::uint32_t>(item.block_network_id);
    if ((item.item_id == 0 && block != 0) ||
        (block != 0 && !ProjectP2225BlockNetworkIdToP2193(block))) {
      unsupported_ = true;
    }
    if (SourceOnlyItem(item.item_id) || SourceOnlyVariant(item.item_id, item.metadata)) {
      omit_row_ = true;
      return;
    }
    if (!binding_.ToTargetItemId(item.item_id)) {
      unsupported_ = true;
      return;
    }
    AppendP2193CatalogItem(row_, item, binding_);
  }
  bool EndRecipe() {
    if (!omit_row_) AddName(name_);
    EndRow();
    return true;
  }

  void BeginTail() {}
  void TailVector(unsigned, std::uint32_t, std::string_view) { FlushRows(); }
  void TailTuple(unsigned fields, const std::array<std::int32_t, 6>& values,
                 std::string_view) {
    BeginRow();
    for (unsigned index = 0; index < fields; ++index) {
      if (fields == 6 && index % 2 != 0) {
        if (SourceOnlyVariant(values[index - 1], values[index])) omit_row_ = true;
        WriteSigned(values[index]);
      } else if (const auto mapped = MapItemId(values[index])) {
        WriteSigned(*mapped);
      }
    }
    EndRow();
  }
  void Reducers(std::uint32_t, std::string_view) { FlushRows(); }
  void ReducerInput(std::int32_t input, std::string_view,
                    std::uint32_t, std::string_view count) {
    EndReducer();
    BeginRow();
    reducer_pending_ = true;
    // getIdAux packs a signed item ID above the unchanged low 16 aux bits.
    const auto bits = std::bit_cast<std::uint32_t>(input);
    const auto id = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(bits >> 16));
    if (const auto mapped = MapItemId(id)) {
      const auto target = (static_cast<std::uint32_t>(static_cast<std::uint16_t>(*mapped)) << 16)
                          | (bits & 0xffffU);
      AppendP2193CatalogSigned32(row_, target);
    }
    Raw(count);
  }
  void ReducerOutput(std::int32_t id, std::int32_t count, std::string_view) {
    if (const auto mapped = MapItemId(id)) WriteSigned(*mapped);
    WriteSigned(count);
  }
  void Clear(bool clear, std::string_view bytes) {
    clears_catalog_ = clear;
    EndReducer();
    FlushRows();
    output_.append(bytes);
  }
  void EndTail(std::string_view) {}

  P2225InventoryConversionStatus Finish(const P2225InventoryCursor& cursor,
                                        std::string& output, P2193RecipeCatalog& catalog) {
    using Status = P2225InventoryConversionStatus;
    if (unsupported_) return Status::Unsupported;
    if (!clears_catalog_) {
      for (const auto& name : catalog.names_) AddName(name);
    }
    if (too_large_) return Status::TooLarge;
    const auto status = output_.finish(cursor, false, output);
    if (status == Status::Converted) catalog = std::move(additions_);
    return status;
  }

 private:
  static bool SourceOnlyItem(std::int32_t id) {
    return id == 791 || id == -1247 || id == -1248 || id == -1251;
  }
  static bool SourceOnlyItem(std::string_view name) {
    return name == "minecraft:frostbite_spawn_egg" || name == "minecraft:icicle" ||
           name == "minecraft:ice_crystal" || name == "minecraft:disc_press";
  }
  // The two potions added after 2193 also occupy the next two tipped-arrow values.
  static bool SourceOnlyPotion(std::int64_t metadata) { return metadata == 47 || metadata == 48; }
  static bool SourceOnlyArrow(std::int64_t metadata) { return metadata == 48 || metadata == 49; }
  static bool SourceOnlyVariant(std::int32_t id, std::int64_t metadata) {
    if (id == 303) return SourceOnlyArrow(metadata);
    return (id == 430 || id == 571 || id == 572) && SourceOnlyPotion(metadata);
  }

  std::optional<std::int16_t> MapItemId(std::int32_t id) {
    if (SourceOnlyItem(id)) {
      omit_row_ = true;
      return std::nullopt;
    }
    const auto mapped = id == 0 ? std::nullopt : binding_.ToTargetItemId(id);
    if (!mapped) unsupported_ = true;
    return mapped;
  }
  std::string_view NormalizeName(const P2225IngredientView& ingredient) const {
    if (binding_.ContainsName(ingredient.value)) return ingredient.value;
    const auto separator = ingredient.value.rfind(':');
    if (separator == std::string_view::npos || ingredient.metadata < 0 ||
        ingredient.metadata == 32767) return ingredient.value;
    const auto suffix = ingredient.value.substr(separator + 1);
    if (suffix.empty() || (suffix.size() > 1 && suffix.front() == '0') ||
        suffix.front() < '0' || suffix.front() > '9') return ingredient.value;
    std::int32_t metadata = 0;
    const auto end = suffix.data() + suffix.size();
    const auto parsed = std::from_chars(suffix.data(), end, metadata);
    if (parsed.ec != std::errc{} || parsed.ptr != end || metadata != ingredient.metadata)
      return ingredient.value;
    return ingredient.value.substr(0, separator);
  }
  bool WriteIngredient(const P2225IngredientView& ingredient, P2225InventoryWriter& writer) {
    if (ingredient.kind != P2225IngredientKind::Named) {
      writer.append(ingredient.raw_bytes);
      return true;
    }

    const auto name = NormalizeName(ingredient);
    if (SourceOnlyItem(name)) return false;
    if (!binding_.ContainsName(name)) {
      unsupported_ = true;
      return false;
    }
    if ((name == "minecraft:arrow" && SourceOnlyArrow(ingredient.metadata)) ||
        ((name == "minecraft:potion" || name == "minecraft:splash_potion" ||
          name == "minecraft:lingering_potion") &&
         SourceOnlyPotion(ingredient.metadata))) return false;
    if (name == ingredient.value) {
      writer.append(ingredient.raw_bytes);
    } else {
      // Only the name string changes. The numeric metadata stays in its own field.
      const auto name_offset = static_cast<std::size_t>(ingredient.value_bytes.data() - ingredient.raw_bytes.data());
      writer.append(ingredient.raw_bytes.substr(0, name_offset));
      writer.var32(static_cast<std::uint32_t>(name.size()));
      writer.append(name);
      writer.append(ingredient.raw_bytes.substr(name_offset + ingredient.value_bytes.size()));
    }
    return true;
  }

  void WriteSigned(std::int32_t value) {
    AppendP2193CatalogSigned32(row_, std::bit_cast<std::uint32_t>(value));
  }
  void AddName(std::string_view name) {
    if (name.empty() || additions_.Contains(name)) return;
    if (additions_.names_.size() >= 65536 ||
        name.size() > kP2225InventoryBodyBudget - additions_.name_bytes_) {
      too_large_ = true;
      return;
    }
    additions_.names_.emplace(name);
    additions_.name_bytes_ += name.size();
  }
  void AppendFinished(P2225InventoryWriter& from, P2225InventoryWriter& to) {
    using Status = P2225InventoryConversionStatus;
    std::string bytes;
    const auto status = from.finish(P2225InventoryCursor({}), false, bytes);
    if (status == Status::Converted) to.append(bytes);
    if (status == Status::TooLarge) too_large_ = true;
    if (status == Status::Unsupported) unsupported_ = true;
    from = P2225InventoryWriter{};
  }
  void BeginRow() {
    row_ = P2225InventoryWriter{};
    omit_row_ = false;
    name_ = {};
  }
  void EndRow() {
    if (omit_row_) return;
    AppendFinished(row_, rows_);
    ++rows_count_;
  }
  void EndReducer() {
    if (std::exchange(reducer_pending_, false)) EndRow();
  }
  void FlushRows() {
    if (std::exchange(writing_rows_, true)) {
      output_.var32(std::exchange(rows_count_, 0));
      AppendFinished(rows_, output_);
    }
  }

  const P2193ItemBinding& binding_;
  P2193RecipeCatalog additions_;
  P2225InventoryWriter row_;
  P2225InventoryWriter rows_;
  P2225InventoryWriter unlock_;
  P2225InventoryWriter output_;
  std::string_view name_;
  std::uint32_t rows_count_ = 0;
  std::uint32_t unlock_remaining_ = 0;
  std::uint32_t unlock_count_ = 0;
  bool writing_rows_ = false;
  bool next_unlock_list_ = false;
  bool reducer_pending_ = false;
  bool omit_row_ = false;
  bool clears_catalog_ = false;
  bool unsupported_ = false;
  bool too_large_ = false;
};

}  // namespace detail

// Keep the source UUID and network ID for every retained recipe so that
// subsequent stack requests refer to the original BDS recipe.
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225CraftingDataToP2193(
    std::string_view body, const P2193ItemBinding& binding, std::string& output,
    P2193RecipeCatalog& catalog) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  detail::P2193CraftingDirectoryWriter writer(binding);
  const auto status = ReadP2225CraftingData(cursor, writer);
  if (status == P2225CraftingReadStatus::Malformed) return Status::Malformed;
  if (status != P2225CraftingReadStatus::Complete) return Status::Unsupported;
  return writer.Finish(cursor, output, catalog);
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225RecipeUnlocksToP2193(
    std::string_view body, const P2193RecipeCatalog& catalog, std::string& output) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  detail::P2225InventoryCursor cursor(body);
  const auto operation = cursor.take(4);
  const auto count = cursor.var32();
  if (!cursor.countFits(count, 1)) return Status::Malformed;

  std::string names;
  std::uint32_t retained = 0;
  for (std::uint32_t index = 0; index < count; ++index) {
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
  detail::P2225InventoryWriter writer;
  writer.append(operation);
  writer.var32(retained);
  writer.append(names);
  return writer.finish(cursor, false, output);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2193_CRAFTING_DIRECTORY_H_
