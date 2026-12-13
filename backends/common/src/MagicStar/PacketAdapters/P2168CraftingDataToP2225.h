#pragma once

#include <array>
#include <bit>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2168CatalogItemToP2225.h"
#include "MagicStar/PacketAdapters/P2225CraftingDataReader.h"

namespace magicstar::packet_adapters {
namespace detail {

class P2168CraftingDataToP2225Writer {
 public:
  explicit P2168CraftingDataToP2225Writer(const P2168ToP2225ItemBinding& binding)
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
  void Item(const P2225ItemView& item) { WriteP2168CatalogItemForClient(writer_, item, binding_); }
  void UnlockHeader(const P2225CraftingUnlockView& unlock) {
    Raw(unlock.present_bytes);
    Raw(unlock.context_bytes);
    Raw(unlock.has_ingredients_bytes);
  }

  void BeginTail() {}
  void TailVector(unsigned, std::uint32_t, std::string_view count) { Raw(count); }
  void TailTuple(unsigned fields, const std::array<std::int32_t, 6>& values, std::string_view) {
    // Potion conversions interleave item IDs and aux. Container conversions
    // hold three item IDs.
    const auto stride = fields == 6 ? 2U : 1U;
    for (unsigned index = 0; index < fields; index += stride) {
      WriteItemId(values[index]);
      if (stride == 2) WriteP2168CatalogVarInt(writer_, values[index + 1]);
    }
  }
  void Reducers(std::uint32_t, std::string_view count) { Raw(count); }
  void ReducerInput(std::int32_t packed, std::string_view,
                    std::uint32_t, std::string_view output_count) {
    const auto bits = std::bit_cast<std::uint32_t>(packed);
    const auto source_id = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(bits >> 16));
    if (const auto client_id = MapItemId(source_id)) {
      const auto client_bits = static_cast<std::uint32_t>(static_cast<std::uint16_t>(*client_id));
      WriteP2168CatalogVarInt(
          writer_, std::bit_cast<std::int32_t>((client_bits << 16) | (bits & 0xffffU)));
    }
    Raw(output_count);
  }
  void ReducerOutput(std::int32_t id, std::int32_t count, std::string_view) {
    WriteItemId(id);
    WriteP2168CatalogVarInt(writer_, count);
  }
  void Clear(bool, std::string_view bytes) { Raw(bytes); }
  void EndTail(std::string_view) {}

  P2225InventoryConversionStatus Finish(std::string& output) { return writer_.finish(output); }

 private:
  std::optional<std::int16_t> MapItemId(std::int32_t id) {
    // Mixes and reducers require registered items. Zero is only an empty-stack ID.
    if (const auto mapped = binding_.ToClientItemId(id); mapped && id != 0) return mapped;
    writer_.unsupported();
    return std::nullopt;
  }
  void WriteItemId(std::int32_t id) {
    if (const auto mapped = MapItemId(id)) WriteP2168CatalogVarInt(writer_, *mapped);
  }

  const P2168ToP2225ItemBinding& binding_;
  P2225InventoryWriter writer_;
};

}  // namespace detail

// Preserve named descriptors and backend recipe UUIDs and handles for requests.
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2168CraftingDataToP2225(
    std::string_view body, std::string& output, const P2168ToP2225ItemBinding& binding) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;

  detail::P2225InventoryCursor cursor(body);
  detail::P2168CraftingDataToP2225Writer writer(binding);
  const auto status = ReadP2225CraftingData(cursor, writer);
  if (status == P2225CraftingReadStatus::Malformed) return Status::Malformed;
  if (status != P2225CraftingReadStatus::Complete) return Status::Unsupported;
  return writer.Finish(output);
}

}  // namespace magicstar::packet_adapters
