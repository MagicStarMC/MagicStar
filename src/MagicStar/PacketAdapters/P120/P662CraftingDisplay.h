#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "MagicStar/PacketAdapters/P120/P662CreativeContent.h"
#include "MagicStar/PacketAdapters/P120/P671CraftingData.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP662CraftingDataPacketId = 52;

struct P662CraftingDisplayDiagnostics {
    std::uint32_t source_recipes = 0;
    std::uint32_t retained_shaped = 0;
    std::uint32_t retained_shapeless = 0;
    std::uint32_t asymmetric_not_published = 0;
    std::uint32_t conditional_not_published = 0;
};

namespace detail {

inline std::optional<P671RecipeIngredientIdentity> ResolveP662CraftingIngredient(
    const void* context, std::string_view name, std::int32_t metadata) {
    if (!context || metadata != 0) return std::nullopt;
    // Look on the pinned vanilla list, not in a general catalogue's aliases
    // or Editor rows. An ID is proof only when it corresponds to this name.
    const auto row = std::lower_bound(kP2168ItemRegistryFacts.begin(), kP2168ItemRegistryFacts.end(), name,
        [](const auto& item, auto key) { return item.name < key; });
    if (row == kP2168ItemRegistryFacts.end() || row->name != name) return std::nullopt;
    const auto id = static_cast<const P662CatalogueBinding*>(context)->targetId(row->source_id);
    if (!id) return std::nullopt;
    return P671RecipeIngredientIdentity{*id, 0};
}

inline std::optional<P671PlainRecipeOutputIdentity> ResolveP662CraftingOutput(
    const void* context, const P2225ItemView& item) {
    if (!context || item.metadata != 0) return std::nullopt;
    // The common legacy recipe emitter first rejects non-plain output data.
    const auto id = static_cast<const P662CatalogueBinding*>(context)->targetId(item.item_id);
    const auto block = item.block_network_id == 0 ? std::optional{0U}
        : ProjectP2225TerrainToP662(static_cast<std::uint32_t>(item.block_network_id));
    if (!id || !block) return std::nullopt;
    return P671PlainRecipeOutputIdentity{*id, 0, *block};
}

// Reuse legacy numeric descriptor/item encoding only. 662 has no symmetric
// byte after priority. Drop it only if reflecting every source row leaves
// the precise grid unchanged, independent of the value the server sent.
class P662CraftingWriter final : public P671CraftingDataWriter {
    using Legacy = P671CraftingDataWriter;

public:
    explicit P662CraftingWriter(const P671CraftingIdentities& identities) : Legacy(identities) {}

    void BeginRecipe(std::uint32_t tag) {
        candidate_ = tag == 0 || tag == 1;
        shaped_ = tag == 1;
        have_outputs_ = seen_unlock_ = conditional_ = invalid_blank_ = false;
        footer_fields_ = width_ = height_ = filled_ = 0;
        Legacy::BeginRecipe(tag);
    }

    void Grid(std::int32_t width, std::int32_t height, std::string_view dimensions,
              std::uint32_t count, std::string_view count_bytes) {
        if (shaped_ && width > 0 && width <= 3 && height > 0 && height <= 3) {
            width_ = static_cast<std::size_t>(width);
            height_ = static_cast<std::size_t>(height);
        }
        Legacy::Grid(width, height, dimensions, count, count_bytes);
    }

    void Ingredient(const P2225IngredientView& item) {
        if (shaped_ && !seen_unlock_ && width_ && filled_ < cells_.size()) {
            cells_[filled_++] = {item.kind, item.value, item.metadata, item.count};
            if (item.kind == P2225IngredientKind::Empty && item.count != 0) invalid_blank_ = true;
        }
        Legacy::Ingredient(item);
    }

    void Outputs(std::uint32_t count, std::string_view bytes) {
        have_outputs_ = candidate_;
        Legacy::Outputs(count, bytes);
    }

    void Raw(std::string_view bytes) {
        if (have_outputs_ && !seen_unlock_) {
            // The shared reader visits UUID, station, priority, and for
            // shaped recipes the exact symmetry bool before UnlockHeader.
            ++footer_fields_;
            if (shaped_ && footer_fields_ == 4) {
                if (bytes.size() != 1 || (bytes[0] != '\0' && bytes[0] != '\1')) invalid_footer = true;
                return;
            }
        } else if (candidate_ && seen_unlock_) {
            // The single Raw after UnlockHeader is this native recipe's ID.
            P2225InventoryCursor id(bytes);
            const auto value = id.var32();
            if (!id.finished()) invalid_footer = true;
            if (value) seen_ids.push_back(value);
        }
        Legacy::Raw(bytes);
    }

    void UnlockHeader(const P2225CraftingUnlockView& unlock) {
        if (candidate_ && footer_fields_ != (shaped_ ? 4 : 3)) invalid_footer = true;
        seen_unlock_ = true;
        constexpr std::int32_t alwaysUnlocked = 1;
        conditional_ = candidate_ && unlock.present &&
            (unlock.context != alwaysUnlocked || unlock.has_ingredients);
        Legacy::UnlockHeader(unlock);
    }

    bool EndRecipe() {
        if (!candidate_ || invalid_blank_) return true;
        if (conditional_) {
            ++summary.conditional_not_published;
            return true;
        }
        if (shaped_ && !MirrorInvariant()) {
            ++summary.asymmetric_not_published;
            return true;
        }
        const auto before = diagnostics.retained_recipes;
        const auto keep_reading = Legacy::EndRecipe();
        if (diagnostics.retained_recipes != before) {
            if (shaped_) ++summary.retained_shaped;
            else ++summary.retained_shapeless;
        }
        return keep_reading;
    }

    P662CraftingDisplayDiagnostics summary;
    std::vector<std::uint32_t> seen_ids;
    bool invalid_footer = false;

private:
    struct Cell {
        P2225IngredientKind type = P2225IngredientKind::Empty;
        std::string_view name;
        std::int32_t metadata = 0;
        std::int32_t count = 0;
        bool operator==(const Cell&) const = default;
    };

    [[nodiscard]] bool MirrorInvariant() const {
        if (!width_ || !height_ || filled_ != width_ * height_) return false;
        for (std::size_t row = 0; row < height_; ++row) {
            for (std::size_t column = 0; column < width_ / 2; ++column) {
                const auto start = row * width_;
                if (cells_[start + column] != cells_[start + width_ - 1 - column]) return false;
            }
        }
        return true;
    }

    std::array<Cell, 9> cells_{};
    std::size_t width_ = 0, height_ = 0, filled_ = 0, footer_fields_ = 0;
    bool candidate_ = false, shaped_ = false, have_outputs_ = false, seen_unlock_ = false;
    bool conditional_ = false, invalid_blank_ = false;
};

} // namespace detail

// Clientbound read-only #52. The caller must use the verified same-generation
// binding for #11, #162, and the #145 already sent to this connection. This
// does not translate unlock notifications, requests, or inventory mutations.
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225CraftingDisplayToP662(
    std::string_view body, std::string& output, const P662CatalogueBinding* binding,
    P662CraftingDisplayDiagnostics* diagnostics = nullptr) {
    using Status = P2225InventoryConversionStatus;
    if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
    const P671CraftingIdentities identities{binding, detail::ResolveP662CraftingIngredient,
                                            detail::ResolveP662CraftingOutput};
    detail::P2225InventoryCursor cursor(body);
    detail::P662CraftingWriter visitor(identities);
    const auto read = ReadP2225CraftingData(cursor, visitor);
    if (read == P2225CraftingReadStatus::Malformed || visitor.invalid_footer) return Status::Malformed;
    if (read != P2225CraftingReadStatus::Complete || !binding) return Status::Unsupported;
    std::sort(visitor.seen_ids.begin(), visitor.seen_ids.end());
    if (std::adjacent_find(visitor.seen_ids.begin(), visitor.seen_ids.end()) != visitor.seen_ids.end())
        return Status::Malformed;
    if (visitor.too_large) return Status::TooLarge;

    const auto& counts = visitor.diagnostics;
    if (counts.retained_recipes == 0 && (counts.source_recipes || counts.source_potion_recipes ||
        counts.source_container_recipes || counts.source_reducers))
        return Status::Unsupported; // Not an empty replacement for a real catalogue.
    std::string entries;
    const auto status = visitor.recipes.finish(entries);
    if (status != Status::Converted) return status;
    detail::P2225InventoryWriter target;
    target.var32(counts.retained_recipes);
    target.append(entries);
    target.append(std::string_view("\0\0\0", 3)); // Unprojected potion/container/reducer families.
    if (visitor.clear_recipes) target.one();
    else target.zero();
    const auto result = target.finish(output);
    if (result == Status::Converted && diagnostics) {
        visitor.summary.source_recipes = counts.source_recipes;
        *diagnostics = visitor.summary;
    }
    return result;
}

} // namespace magicstar::packet_adapters
