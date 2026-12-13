#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P1001WorkbenchCatalog.h"

namespace magicstar::packet_adapters {

struct P1001PreparedCraftingData {
  std::string body;
  std::shared_ptr<const P1001WorkbenchCatalog> workbench_catalog;
};

namespace detail {

enum class P1001RecipeKind : std::int32_t {
  Shapeless = 0,
  Shaped = 1,
  Multi = 4,
  UserDataShapeless = 5,
  ShapelessChemistry = 6,
  ShapedChemistry = 7,
  SmithingTransform = 8,
  SmithingTrim = 9,
};

inline constexpr std::array kP2225RecipeFamilyOrder{
    P1001RecipeKind::Shaped, P1001RecipeKind::Shapeless, P1001RecipeKind::Multi,
    P1001RecipeKind::UserDataShapeless, P1001RecipeKind::ShapelessChemistry,
    P1001RecipeKind::ShapedChemistry, P1001RecipeKind::SmithingTransform,
    P1001RecipeKind::SmithingTrim,
};

class P1001CraftingDataConversion {
 public:
  P1001CraftingDataConversion(std::string_view body, const P1001ToP2225ItemBinding& binding,
                              const P1001ExactBlockProjection* exact_blocks)
      : source_(body), binding_(binding), exact_blocks_(exact_blocks) {}

  P2225InventoryConversionStatus Convert(
      std::string& output, std::shared_ptr<const P1001WorkbenchCatalog>* workbench_catalog = nullptr) {
    const auto count = source_.var32();
    if (!source_.countFits(count, 1)) return Status::Malformed;
    constexpr std::uint32_t kWorkbenchCatalogLimit = 65'536;
    const bool index_workbench = workbench_catalog && count <= kWorkbenchCatalogLimit;
    std::vector<P1001WorkbenchRecipe> workbench_recipes;
    if (index_workbench) workbench_recipes.reserve(count);
    std::array<RecipeFamily, kP2225RecipeFamilyOrder.size()> families;
    std::size_t recipe_bytes = 0;
    std::string row;
    for (std::uint32_t index = 0; index < count; ++index) {
      const auto kind = static_cast<P1001RecipeKind>(source_.signed32());
      if (!source_.valid()) return Status::Malformed;
      const auto family = std::ranges::find(kP2225RecipeFamilyOrder, kind);
      if (family == kP2225RecipeFamilyOrder.end()) return Status::Unsupported;

      P2225InventoryWriter recipe;
      auto* workbench_recipe = index_workbench ? &workbench_recipes.emplace_back() : nullptr;
      if (!AppendRecipe(kind, recipe, workbench_recipe)) return read_error_;
      const auto status = recipe.finish(row);
      if (status != Status::Converted) return status;
      // Regrouping requires staging rows, so every family shares one budget.
      if (row.size() > kP2225InventoryBodyBudget - recipe_bytes) return Status::TooLarge;
      recipe_bytes += row.size();
      auto& destination = families[static_cast<std::size_t>(family - kP2225RecipeFamilyOrder.begin())];
      ++destination.count;
      destination.rows.append(row);
    }

    P2225InventoryWriter writer;
    for (const auto& family : families) {
      writer.var32(family.count);
      writer.append(family.rows);
    }
    if (!AppendTail(writer)) return Status::Malformed;
    std::string converted;
    const auto status = writer.finish(source_, false, converted);
    if (status != Status::Converted) return status;
    // A delta does not establish a complete, unambiguous recipe catalog.
    if (index_workbench && clear_recipes_) {
      *workbench_catalog = std::make_shared<P1001WorkbenchCatalog>(std::move(workbench_recipes));
    } else if (workbench_catalog) {
      workbench_catalog->reset();
    }
    output.swap(converted);
    return Status::Converted;
  }

 private:
  using Status = P2225InventoryConversionStatus;

  struct RecipeFamily {
    std::uint32_t count = 0;
    std::string rows;
  };

  bool UnsupportedGrammar() {
    read_error_ = Status::Unsupported;
    return false;
  }

  static void AppendIngredientType(P2225InventoryWriter& writer, std::string_view type) {
    writer.one();
    writer.var32(static_cast<std::uint32_t>(type.size()));
    writer.append(type);
  }

  static void AppendNamedIngredient(P2225InventoryWriter& writer, std::string_view name,
                                     std::int16_t aux) {
    AppendIngredientType(writer, "name");
    writer.var32(static_cast<std::uint32_t>(name.size()));
    writer.append(name);
    WriteP1001CatalogSigned32(writer, aux);
  }

  std::int16_t ReadSigned16() {
    return std::bit_cast<std::int16_t>(ReadP2225ItemFixed16(source_));
  }

  bool AppendIngredient(P2225InventoryWriter& writer, P1001WorkbenchRecipe* workbench = nullptr) {
    const auto selector = source_.byte();
    if (!source_.valid()) return false;
    switch (selector) {
      case 0:
        writer.zero();
        WriteP1001CatalogSigned32(writer, 32767);
        break;
      case 1: {
        const auto id = ReadSigned16();
        if (!source_.valid()) return false;
        if (id == 0) {
          writer.unsupported();
          break;
        }
        const auto aux = ReadSigned16();
        const auto name = binding_.FindBackendItemName(id);
        if (name) AppendNamedIngredient(writer, *name, aux);
        else writer.unsupported();
        if (workbench && name && *name != "minecraft:air") {
          workbench->ingredient_id = id;
          workbench->ingredient_aux = aux;
        }
        break;
      }
      case 2: {
        const auto start = source_.offset();
        source_.slice();
        source_.take(1);
        AppendIngredientType(writer, "molang");
        writer.append(source_.since(start));
        writer.zero();
        break;
      }
      case 3: {
        const auto start = source_.offset();
        source_.slice();
        AppendIngredientType(writer, "item_tag");
        writer.append(source_.since(start));
        WriteP1001CatalogSigned32(writer, 32767);
        break;
      }
      case 4: {
        const auto name = source_.slice();
        const auto aux = ReadSigned16();
        const auto id = binding_.FindBackendItemId(name);
        if (id) AppendNamedIngredient(writer, name, aux);
        else writer.unsupported();
        if (workbench && id && name != "minecraft:air") {
          workbench->ingredient_id = *id;
          workbench->ingredient_aux = aux;
        }
        break;
      }
      default:
        return UnsupportedGrammar();
    }
    const auto count_start = source_.offset();
    const auto count = source_.signed32();
    if (!source_.valid() || count < 0) return false;
    if (workbench && count > 0 && count <= 64) {
      workbench->ingredient_count = static_cast<std::uint8_t>(count);
    }
    writer.append(source_.since(count_start));
    return true;
  }

  bool AppendIngredients(P2225InventoryWriter& writer, std::uint32_t count) {
    if (!source_.countFits(count, 2)) return false;
    for (std::uint32_t index = 0; index < count; ++index) {
      if (!AppendIngredient(writer)) return false;
    }
    return true;
  }

  bool AppendIngredientList(P2225InventoryWriter& writer, P1001WorkbenchRecipe* workbench = nullptr) {
    const auto count = CopyVarUInt(writer);
    if (workbench && count == 1) return AppendIngredient(writer, workbench);
    return AppendIngredients(writer, count);
  }

  bool AppendShapedGrid(P2225InventoryWriter& writer) {
    const auto start = source_.offset();
    const auto width = source_.signed32();
    const auto height = source_.signed32();
    if (width <= 0 || height <= 0 || !source_.valid()) return false;
    const auto count = static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height);
    if (count > std::numeric_limits<std::uint32_t>::max()) return false;
    writer.append(source_.since(start));
    writer.var32(static_cast<std::uint32_t>(count));
    return AppendIngredients(writer, static_cast<std::uint32_t>(count));
  }

  bool AppendUnlock(P2225InventoryWriter& writer) {
    const auto context = source_.byte();
    if (!source_.valid()) return false;
    if (context > 3) return UnsupportedGrammar();
    // Every legacy recipe of this family carries an unlock context.
    writer.one();
    WriteP1001CatalogSigned32(writer, context);
    if (context != 0) {
      writer.zero();
      return true;
    }
    writer.one();
    return AppendIngredientList(writer);
  }

  bool AppendRecipe(P1001RecipeKind kind, P2225InventoryWriter& writer, P1001WorkbenchRecipe* identity) {
    auto start = source_.offset();
    if (kind == P1001RecipeKind::Multi) {
      source_.take(16);
      const auto network_id = source_.var32();
      if (identity) identity->network_id = network_id;
      writer.append(source_.since(start));
      return source_.valid();
    }

    source_.slice();
    if (!source_.valid()) return false;
    writer.append(source_.since(start));
    if (kind == P1001RecipeKind::SmithingTransform || kind == P1001RecipeKind::SmithingTrim) {
      if (!AppendIngredients(writer, 3)) return false;
      if (kind == P1001RecipeKind::SmithingTransform &&
          !AppendP1001CatalogItemForP2225(source_, writer, binding_, exact_blocks_)) return false;
      start = source_.offset();
      source_.slice();
      const auto network_id = source_.var32();
      if (identity) identity->network_id = network_id;
      writer.append(source_.since(start));
      return source_.valid();
    }

    const auto shaped = kind == P1001RecipeKind::Shaped || kind == P1001RecipeKind::ShapedChemistry;
    auto* workbench = kind == P1001RecipeKind::Shapeless ? identity : nullptr;
    if (shaped ? !AppendShapedGrid(writer) : !AppendIngredientList(writer, workbench)) return false;
    const auto outputs = CopyVarUInt(writer);
    if (!source_.countFits(outputs, 1)) return false;
    if (outputs != 1) workbench = nullptr;
    std::string_view result_user_data;
    for (std::uint32_t index = 0; index < outputs; ++index) {
      if (!AppendP1001CatalogItemForP2225(source_, writer, binding_, exact_blocks_,
                                         workbench ? &workbench->result : nullptr, &result_user_data)) return false;
    }
    start = source_.offset();
    source_.take(16);
    const auto block = source_.slice();
    source_.signed32();  // Priority.
    if (shaped) source_.boolean();
    writer.append(source_.since(start));
    if (!AppendUnlock(writer)) return false;
    const auto network_id = CopyVarUInt(writer);
    if (identity) {
      identity->network_id = network_id;
      if (workbench && block == "crafting_table" && workbench->ingredient_count != 0 &&
          workbench->result.count > 0 && workbench->result.count <= 64 &&
          workbench->result.aux <= 32767 && network_id != 0) {
        workbench->result_user_data = result_user_data;
      } else {
        identity->ingredient_id = 0;
      }
    }
    return source_.valid();
  }

  std::uint32_t CopyVarUInt(P2225InventoryWriter& writer) {
    const auto start = source_.offset();
    const auto value = source_.var32();
    writer.append(source_.since(start));
    return value;
  }

  std::optional<std::int16_t> MapNonEmptyItem(P2225InventoryWriter& writer, std::int32_t id) const {
    const auto mapped = binding_.ToClientItemId(id);
    if (!mapped || *mapped == 0) {
      writer.unsupported();
      return std::nullopt;
    }
    return mapped;
  }

  void AppendMappedItem(P2225InventoryWriter& writer, std::int32_t id) const {
    if (const auto mapped = MapNonEmptyItem(writer, id)) WriteP1001CatalogSigned32(writer, *mapped);
  }

  bool AppendTail(P2225InventoryWriter& writer) {
    for (const auto fields : {6U, 3U}) {
      const auto count = CopyVarUInt(writer);
      if (!source_.countFits(count, fields)) return false;
      for (std::uint32_t index = 0; index < count; ++index) {
        for (unsigned field = 0; field < fields; ++field) {
          const auto start = source_.offset();
          const auto value = source_.signed32();
          if (!source_.valid()) return false;
          if (fields == 6 && field % 2 != 0) writer.append(source_.since(start));
          else AppendMappedItem(writer, value);
        }
      }
    }
    const auto reducers = CopyVarUInt(writer);
    if (!source_.countFits(reducers, 2)) return false;
    for (std::uint32_t index = 0; index < reducers; ++index) {
      // The wire stores the signed item ID above the unchanged 16-bit aux.
      const auto bits = std::bit_cast<std::uint32_t>(source_.signed32());
      const auto id = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(bits >> 16));
      if (const auto mapped = MapNonEmptyItem(writer, id)) {
        const auto projected = (static_cast<std::uint32_t>(static_cast<std::uint16_t>(*mapped)) << 16)
                               | (bits & 0xffffU);
        WriteP1001CatalogSigned32(writer, std::bit_cast<std::int32_t>(projected));
      }
      const auto outputs = CopyVarUInt(writer);
      if (!source_.countFits(outputs, 2)) return false;
      for (std::uint32_t item = 0; item < outputs; ++item) {
        AppendMappedItem(writer, source_.signed32());
        const auto start = source_.offset();
        const auto amount = source_.signed32();
        if (!source_.valid() || amount < 0) return false;
        writer.append(source_.since(start));
      }
    }
    const auto start = source_.offset();
    clear_recipes_ = source_.boolean();
    writer.append(source_.since(start));
    return source_.valid();
  }

  P2225InventoryCursor source_;
  const P1001ToP2225ItemBinding& binding_;
  const P1001ExactBlockProjection* exact_blocks_;
  Status read_error_ = Status::Malformed;
  bool clear_recipes_ = false;
};

}  // namespace detail

[[nodiscard]] inline P2225InventoryConversionStatus PrepareP1001CraftingDataToP2225(
    std::string_view body, P1001PreparedCraftingData& output, const P1001ToP2225ItemBinding& binding,
    const P1001ExactBlockProjection* exact_blocks = nullptr) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
  P1001PreparedCraftingData prepared;
  const auto status = detail::P1001CraftingDataConversion(body, binding, exact_blocks)
                          .Convert(prepared.body, &prepared.workbench_catalog);
  if (status == Status::Converted) output = std::move(prepared);
  return status;
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP1001CraftingDataToP2225(
    std::string_view body, std::string& output, const P1001ToP2225ItemBinding& binding,
    const P1001ExactBlockProjection* exact_blocks = nullptr) {
  if (body.size() > kP2225InventoryBodyBudget) return P2225InventoryConversionStatus::TooLarge;
  return detail::P1001CraftingDataConversion(body, binding, exact_blocks).Convert(output);
}

}  // namespace magicstar::packet_adapters
