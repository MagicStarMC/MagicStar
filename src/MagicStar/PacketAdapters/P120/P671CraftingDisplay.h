#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P120/P671CraftingData.h"
#include "MagicStar/PacketAdapters/P120/P671InventoryDisplay.h"
#include "MagicStar/PacketAdapters/P2168/P2168CraftingData.h"
#include "MagicStar/PacketAdapters/P2168/P2168ItemBinding.h"

namespace magicstar::packet_adapters {

struct P671CraftingDisplayDiagnostics {
    P671CraftingDataDiagnostics catalogue;
    std::uint32_t conditional_recipes_not_published = 0;
};

// Only the bounded name set from the shared unlock reader, not a P2168 item or
// recipe mapping. The 671 and 2225 unlock packet use the same name envelope.
using P671RecipeNameCatalogue = P2168RecipeCatalog;

namespace detail {

inline std::optional<P671RecipeIngredientIdentity> ResolveBoundP671CraftingIngredient(
    const void* context, std::string_view name, std::int32_t metadata) {
    if (!context || metadata != 0) return std::nullopt;
    const auto* source = FindP2168CatalogItemFact(name);
    if (!source) return std::nullopt;
    // Only the exact identifier in both bound registries. Do not interpret
    // numeric suffixes, aliases, wildcard metadata or tag membership.
    const auto& binding = *static_cast<const P671InventoryDisplayBinding*>(context);
    const auto id = binding.targetId(source->source_id);
    if (!id) return std::nullopt;
    return P671RecipeIngredientIdentity{*id, 0};
}

inline std::optional<P671PlainRecipeOutputIdentity> ResolveBoundP671CraftingOutput(
    const void* context, const P2225ItemView& item) {
    if (!context || item.item_id == 0 || !std::in_range<std::int16_t>(item.item_id) ||
        item.count == 0 || item.metadata != 0 || item.user_data != kP671PlainItemExtra)
        return std::nullopt;
    const auto& binding = *static_cast<const P671InventoryDisplayBinding*>(context);
    const auto id = binding.targetId(static_cast<std::int16_t>(item.item_id));
    const auto block = item.block_network_id == 0 ? std::optional{0U}
        : ProjectP2225TerrainToP671(static_cast<std::uint32_t>(item.block_network_id));
    if (!id || !block) return std::nullopt;
    return P671PlainRecipeOutputIdentity{*id, 0, *block};
}

class P671BoundCraftingWriter final : public P671CraftingDataWriter {
public:
    P671BoundCraftingWriter(const P671CraftingIdentities& matches, P671RecipeNameCatalogue* additions)
        : P671CraftingDataWriter(matches), additions_(additions) {}

    void BeginRecipe(std::uint32_t tag) {
        candidate_ = tag == 0 || tag == 1;
        conditional_ = false;
        name_ = {};
        P671CraftingDataWriter::BeginRecipe(tag);
    }

    void RecipeName(std::string_view name) {
        name_ = name;
        P671CraftingDataWriter::RecipeName(name);
    }

    void UnlockHeader(const P2225CraftingUnlockView& unlock) {
        constexpr std::int32_t kAlwaysUnlocked = 1;
        // 671 has no condition field in CraftingData. Its separate unlock
        // notifications are not a substitute for these rule expressions.
        conditional_ = candidate_ && unlock.present &&
            (unlock.context != kAlwaysUnlocked || unlock.has_ingredients);
        P671CraftingDataWriter::UnlockHeader(unlock);
    }

    bool EndRecipe() {
        if (conditional_) {
            ++conditional_recipes;
            return true;
        }
        const auto before = diagnostics.retained_recipes;
        const auto ok = P671CraftingDataWriter::EndRecipe();
        if (ok && additions_ && diagnostics.retained_recipes != before && !additions_->Insert(name_))
            too_large = true;
        return ok;
    }

    std::uint32_t conditional_recipes = 0;

private:
    P671RecipeNameCatalogue* additions_;
    std::string_view name_;
    bool candidate_ = false;
    bool conditional_ = false;
};

} // namespace detail

// Read-only #52. The binding must be the same generation's published inventory
// identity pair. If requested, nextCatalogue starts as the previously delivered
// set and becomes a candidate after conversion; publish it only AFTER send.
[[nodiscard]] inline P671InventoryStatus ConvertP2225CraftingDisplayToP671(
    std::string_view body, std::string& output, const P671InventoryDisplayBinding* binding,
    P671CraftingDisplayDiagnostics* diagnostics = nullptr, P671RecipeNameCatalogue* nextCatalogue = nullptr) {
    using Status = P671InventoryStatus;
    if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
    const P671CraftingIdentities identities{binding, detail::ResolveBoundP671CraftingIngredient,
                                            detail::ResolveBoundP671CraftingOutput};
    detail::P2225InventoryCursor cursor(body);
    P671RecipeNameCatalogue additions;
    detail::P671BoundCraftingWriter visitor(identities, nextCatalogue ? &additions : nullptr);
    const auto read = ReadP2225CraftingData(cursor, visitor);
    if (read == P2225CraftingReadStatus::Malformed) return Status::Malformed;
    if (read != P2225CraftingReadStatus::Complete || !binding) return Status::Unsupported;
    if (visitor.too_large) return Status::TooLarge;
    const auto& counts = visitor.diagnostics;
    if (counts.retained_recipes == 0 && (counts.source_recipes || counts.source_potion_recipes ||
        counts.source_container_recipes || counts.source_reducers))
        return Status::Unsupported;
    if (nextCatalogue && !visitor.clear_recipes && !additions.Append(*nextCatalogue)) return Status::TooLarge;

    std::string recipes;
    const auto status = visitor.recipes.finish(recipes);
    if (status != Status::Converted) return status;
    detail::P2225InventoryWriter target;
    target.var32(counts.retained_recipes);
    target.append(recipes);
    target.append(std::string_view("\0\0\0", 3));
    if (visitor.clear_recipes) target.one();
    else target.zero();
    const auto written = target.finish(output);
    if (written == Status::Converted) {
        if (nextCatalogue) *nextCatalogue = std::move(additions);
        if (diagnostics) *diagnostics = {counts, visitor.conditional_recipes};
    }
    return written;
}

// Clientbound #199. Caller must provide the exact recipe names already sent
// to this same connection generation; never use a candidate before delivery.
[[nodiscard]] inline P671InventoryStatus ConvertP2225RecipeUnlocksToP671(
    std::string_view body, std::string& output, const P671RecipeNameCatalogue& deliveredCatalogue) {
    return ConvertP2225RecipeUnlocksToP2168(body, deliveredCatalogue, output);
}

} // namespace magicstar::packet_adapters
