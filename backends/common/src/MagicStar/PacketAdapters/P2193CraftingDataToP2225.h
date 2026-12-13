#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2193CatalogItemToP2225.h"
#include "MagicStar/PacketAdapters/P2225CraftingDataReader.h"

namespace magicstar::packet_adapters {
namespace detail {

class P2193CraftingDataToP2225Writer {
 public:
  explicit P2193CraftingDataToP2225Writer(const P2193ToP2225ItemBinding& binding)
      : binding_(binding) {}

  void Raw(std::string_view bytes) { writer_.append(bytes); }
  void BeginFamily(std::uint32_t, std::uint32_t, std::string_view count) { Raw(count); }
  void BeginRecipe(std::uint32_t) {}
  bool EndRecipe() { return true; }
  void Grid(std::int32_t, std::int32_t, std::string_view dimensions,
            std::uint32_t, std::string_view count) {
    Raw(dimensions);
    Raw(count);
  }
  void IngredientList(std::uint32_t, std::string_view count) { Raw(count); }
  void Ingredient(const P2225IngredientView& ingredient) { Raw(ingredient.raw_bytes); }
  void Outputs(std::uint32_t, std::string_view count) { Raw(count); }
  void Item(const P2225ItemView& item) { WriteP2225CatalogItemForClient(writer_, item, binding_); }
  void UnlockHeader(const P2225CraftingUnlockView& unlock) {
    Raw(unlock.present_bytes);
    Raw(unlock.context_bytes);
    Raw(unlock.has_ingredients_bytes);
  }

  void BeginTail() {}
  void TailVector(unsigned, std::uint32_t, std::string_view count) { Raw(count); }
  void TailTuple(unsigned fields, const std::array<std::int32_t, 6>& values,
                 std::string_view) {
    // Potion conversions interleave item IDs and aux. Container conversions
    // hold three item IDs with no aux fields.
    const auto stride = fields == 6 ? 2U : 1U;
    for (unsigned index = 0; index < fields; index += stride) {
      WriteItemId(values[index]);
      if (stride == 2) WriteSigned(values[index + 1]);
    }
  }
  void Reducers(std::uint32_t, std::string_view count) { Raw(count); }
  void ReducerInput(std::int32_t packed, std::string_view,
                    std::uint32_t, std::string_view output_count) {
    const auto bits = std::bit_cast<std::uint32_t>(packed);
    const auto source_id = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(bits >> 16));
    if (const auto client_id = MapItemId(source_id)) {
      const auto client_bits = static_cast<std::uint32_t>(static_cast<std::uint16_t>(*client_id));
      WriteSigned(std::bit_cast<std::int32_t>((client_bits << 16) | (bits & 0xffffU)));
    }
    Raw(output_count);
  }
  void ReducerOutput(std::int32_t id, std::int32_t count, std::string_view) {
    WriteItemId(id);
    WriteSigned(count);
  }
  void Clear(bool, std::string_view bytes) { Raw(bytes); }
  void EndTail(std::string_view) {}

  P2225InventoryConversionStatus Finish(std::string& output) { return writer_.finish(output); }

 private:
  std::optional<std::int16_t> MapItemId(std::int32_t id) {
    const auto mapped = binding_.ToClientItemId(id);
    // A mix or reducer references a registered item. The binding also accepts
    // zero for empty Item stacks, which have a different wire field here.
    if (mapped && id != 0) return mapped;
    writer_.unsupported();
    return std::nullopt;
  }
  void WriteItemId(std::int32_t id) {
    if (const auto mapped = MapItemId(id)) WriteSigned(*mapped);
  }
  void WriteSigned(std::int32_t value) {
    const auto bits = std::bit_cast<std::uint32_t>(value);
    writer_.var32((bits << 1) ^ (0U - (bits >> 31)));
  }

  const P2193ToP2225ItemBinding& binding_;
  P2225InventoryWriter writer_;
};

}  // namespace detail

// Both protocols use named recipe descriptors and typed families. Preserve the
// backend's recipe names, UUIDs and network handles for subsequent requests.
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2193CraftingDataToP2225(
    std::string_view body, std::string& output, const P2193ToP2225ItemBinding& binding) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;

  detail::P2225InventoryCursor cursor(body);
  detail::P2193CraftingDataToP2225Writer writer(binding);
  const auto status = ReadP2225CraftingData(cursor, writer);
  if (status == P2225CraftingReadStatus::Malformed) return Status::Malformed;
  if (status != P2225CraftingReadStatus::Complete) return Status::Unsupported;
  return writer.Finish(output);
}

}  // namespace magicstar::packet_adapters
