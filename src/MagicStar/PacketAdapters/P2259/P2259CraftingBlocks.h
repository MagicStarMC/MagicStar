#pragma once

#include "MagicStar/PacketAdapters/P2168/P2168CraftingData.h"
#include "MagicStar/PacketAdapters/P2225/P2225CraftingDataReader.h"
#include "MagicStar/PacketAdapters/P2259/P2259BlockItems.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace magicstar::packet_adapters::p2259 {

[[nodiscard]] inline bool ProjectCraftingBlocks(std::string_view body, std::string& output,
                                               P2168RecipeCatalog* names = nullptr) {
    if (body.size() > kP2225InventoryBodyBudget) return false;

    using Status = P2225InventoryConversionStatus;
    struct Catalog {
        detail::P2225InventoryWriter packet, family, recipe;
        std::string recipeBytes;
        P2168RecipeCatalog* additions = nullptr;
        std::string_view recipeName;
        std::uint32_t remaining = 0;
        std::uint32_t retained = 0;
        bool unavailable = false;
        bool clearsCatalog = false;

        void BeginFamily(std::uint32_t, std::uint32_t count, std::string_view) {
            remaining = count;
            retained = 0;
            if (!count) packet.zero();
        }
        void BeginRecipe(std::uint32_t) {
            unavailable = false;
            recipeName = {};
        }
        void RecipeName(std::string_view name) { recipeName = name; }
        void Raw(std::string_view bytes) { recipe.append(bytes); }
        void Grid(std::int32_t, std::int32_t, std::string_view dimensions, std::uint32_t, std::string_view count) {
            Raw(dimensions);
            Raw(count);
        }
        void IngredientList(std::uint32_t, std::string_view bytes) { Raw(bytes); }
        void Ingredient(const P2225IngredientView& view) { Raw(view.raw_bytes); }
        void Outputs(std::uint32_t, std::string_view bytes) { Raw(bytes); }
        void Item(const P2225ItemView& item) {
            if (!implementation::AppendCatalogItem(recipe, item)) unavailable = true;
        }
        void UnlockHeader(const P2225CraftingUnlockView& unlock) {
            Raw(unlock.present_bytes);
            Raw(unlock.context_bytes);
            Raw(unlock.has_ingredients_bytes);
        }
        bool EndRecipe() {
            // A recipe ID belongs to the complete result list. Dropping one output
            // would advertise a different recipe under BDS's original network ID.
            recipeBytes.clear();
            if (recipe.finish(recipeBytes) != Status::Converted) return false;
            if (!unavailable) {
                if (additions && !additions->Insert(recipeName)) return false;
                family.append(recipeBytes);
                ++retained;
            }
            if (--remaining) return true;
            std::string recipes;
            if (family.finish(recipes) != Status::Converted) return false;
            packet.var32(retained);
            packet.append(recipes);
            return true;
        }

        // These vectors contain item IDs and counts, never Item block hashes.
        void BeginTail() {}
        void TailVector(unsigned, std::uint32_t, std::string_view) {}
        void TailTuple(unsigned, const std::array<std::int32_t, 6>&, std::string_view) {}
        void Reducers(std::uint32_t, std::string_view) {}
        void ReducerInput(std::int32_t, std::string_view, std::uint32_t, std::string_view) {}
        void ReducerOutput(std::int32_t, std::int32_t, std::string_view) {}
        void Clear(bool clear, std::string_view) { clearsCatalog = clear; }
        void EndTail(std::string_view bytes) { packet.append(bytes); }
    } catalog;

    P2168RecipeCatalog additions;
    if (names) catalog.additions = &additions;
    detail::P2225InventoryCursor cursor(body);
    if (ReadP2225CraftingData(cursor, catalog) != P2225CraftingReadStatus::Complete) return false;
    if (names && !catalog.clearsCatalog && !additions.Append(*names)) return false;
    if (catalog.packet.finish(output) != Status::Converted) return false;
    if (names) *names = std::move(additions);
    return true;
}

} // namespace magicstar::packet_adapters::p2259
