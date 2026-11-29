#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225CreativeContent.h"
#include "MagicStar/PacketAdapters/P2225/P2225CraftingDataReader.h"

namespace magicstar::packet_adapters {

struct P2225CraftingDataDiagnostics {
  std::uint32_t sourceRecipeCount = 0;
  std::uint32_t retainedRecipeCount = 0;
  std::uint32_t filteredAbsentUnlockCount = 0;
  std::uint32_t filteredUnavailableCount = 0;
};

namespace detail {
class P1001CraftingDataWriter {
 public:
  void BeginFamily(std::uint32_t, std::uint32_t count, std::string_view) {
    diagnostics.sourceRecipeCount += count;
  }
  void BeginRecipe(std::uint32_t tag) {
    recipe_ = P2225InventoryWriter{};
    recipe_.var32(tag << 1);
    unavailable_ = false;
    absent_unlock_ = false;
  }
  void Raw(std::string_view bytes) { recipe_.append(bytes); }
  void Grid(std::int32_t, std::int32_t, std::string_view dimensions,
            std::uint32_t, std::string_view) {
    recipe_.append(dimensions);
  }
  void IngredientList(std::uint32_t count, std::string_view) {
    recipe_.var32(count);
  }
  void Outputs(std::uint32_t count, std::string_view) { recipe_.var32(count); }
  void Ingredient(P2225IngredientView const& view) {
    switch (view.kind) {
      case P2225IngredientKind::Empty:
        unsupported = unsupported || view.metadata != 32767;
        recipe_.zero();
        break;
      case P2225IngredientKind::Named: {
        recipe_.append(std::string_view("\4", 1));
        recipe_.append(view.value_bytes);
        unsupported =
            unsupported || view.metadata < -32768 || view.metadata > 32767;
        auto bits = static_cast<std::uint16_t>(view.metadata);
        char encoded[]{static_cast<char>(bits), static_cast<char>(bits >> 8)};
        recipe_.append(std::string_view(encoded, 2));
        break;
      }
      case P2225IngredientKind::Molang:
        recipe_.append(std::string_view("\2", 1));
        recipe_.append(view.value_bytes);
        unsupported = unsupported ||
                      static_cast<std::uint8_t>(view.molang_version[1]) != 0;
        recipe_.append(view.molang_version.substr(0, 1));
        break;
      case P2225IngredientKind::ItemTag:
        recipe_.append(std::string_view("\3", 1));
        recipe_.append(view.value_bytes);
        unsupported = unsupported || view.metadata != 32767;
        break;
    }
    recipe_.append(view.count_bytes);
  }
  void Item(P2225ItemView const& view) {
    auto item = parseP2225CreativeItem(view);
    switch (item.status) {
      case P2225CreativeItemStatus::Malformed:
        break;  // The source reader validated the Item.
      case P2225CreativeItemStatus::KnownUnavailable:
        unavailable_ = true;
        break;
      case P2225CreativeItemStatus::UnknownSource:
        unsupported = true;
        break;
      case P2225CreativeItemStatus::Representable:
        writeP1001CreativeItem(recipe_, item);
        break;
    }
  }
  void UnlockHeader(P2225CraftingUnlockView const& unlock) {
    if (!unlock.present) {
      absent_unlock_ = true;
    } else {
      char encoded = static_cast<char>(unlock.context);
      recipe_.append(std::string_view(&encoded, 1));
    }
  }
  bool EndRecipe() {
    if (absent_unlock_)
      ++diagnostics.filteredAbsentUnlockCount;
    else if (unavailable_)
      ++diagnostics.filteredUnavailableCount;
    else {
      std::string bytes;
      P2225InventoryCursor empty({});
      stopped_status = recipe_.finish(empty, false, bytes);
      if (stopped_status != P2225InventoryConversionStatus::Converted)
        return false;
      recipes.append(bytes);
      ++diagnostics.retainedRecipeCount;
    }
    return true;
  }
  void BeginTail() {}
  void TailVector(unsigned, std::uint32_t, std::string_view) {}
  void TailTuple(unsigned, std::array<std::int32_t, 6> const&,
                 std::string_view) {}
  void Reducers(std::uint32_t, std::string_view) {}
  void ReducerInput(std::int32_t, std::string_view, std::uint32_t,
                    std::string_view) {}
  void ReducerOutput(std::int32_t, std::int32_t, std::string_view) {}
  void Clear(bool, std::string_view) {}
  void EndTail(std::string_view bytes) { tail = bytes; }

  P2225CraftingDataDiagnostics diagnostics;
  P2225InventoryWriter recipes;
  bool unsupported = false;
  P2225InventoryConversionStatus stopped_status =
      P2225InventoryConversionStatus::Converted;
  std::string_view tail;

 private:
  P2225InventoryWriter recipe_;
  bool unavailable_ = false;
  bool absent_unlock_ = false;
};
}  // namespace detail

[[nodiscard]] inline P2225InventoryConversionStatus
convertP2225CraftingDataToP1001(
    std::string_view body, std::string& output,
    P2225CraftingDataDiagnostics* diagnostics = nullptr) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) {
    return Status::TooLarge;
  }
  detail::P2225InventoryCursor cursor(body);
  detail::P1001CraftingDataWriter visitor;
  switch (ReadP2225CraftingData(cursor, visitor)) {
    case P2225CraftingReadStatus::Malformed:
      return Status::Malformed;
    case P2225CraftingReadStatus::UnknownGrammar:
      return Status::Unsupported;
    case P2225CraftingReadStatus::Stopped:
      return visitor.stopped_status;
    case P2225CraftingReadStatus::Complete:
      break;
  }
  std::string recipeBytes;
  auto status =
      visitor.recipes.finish(cursor, visitor.unsupported, recipeBytes);
  if (status == Status::Converted) {
    detail::P2225InventoryWriter writer;
    writer.var32(visitor.diagnostics.retainedRecipeCount);
    writer.append(recipeBytes);
    writer.append(visitor.tail);
    status = writer.finish(cursor, false, output);
  }
  if (diagnostics) {
    *diagnostics = visitor.diagnostics;
  }
  return status;
}

}  // namespace magicstar::packet_adapters
