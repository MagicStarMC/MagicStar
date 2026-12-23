#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225CraftingDataReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"

namespace magicstar::packet_adapters {

struct P671RecipeIngredientIdentity {
    std::int16_t id;
    std::int16_t metadata;
};

struct P671PlainRecipeOutputIdentity {
    std::int16_t id;
    std::uint32_t metadata;
    std::uint32_t block_network_id;
};

struct P671CraftingIdentities {
    // Resolve against the exact tables to be published to this client. Return
    // nullopt when item, metadata, or block identity is not established.
    const void* context = nullptr;
    std::optional<P671RecipeIngredientIdentity> (*ingredient)(
        const void*, std::string_view name, std::int32_t metadata) = nullptr;
    // Only return an ordinary stack representable with no extra data; shields
    // and outputs needing NBT, place/break restrictions, etc. are not supported.
    std::optional<P671PlainRecipeOutputIdentity> (*plain_output)(
        const void*, const P2225ItemView&) = nullptr;
};

struct P671CraftingDataDiagnostics {
    std::uint32_t source_recipes = 0;
    std::uint32_t retained_recipes = 0;
    std::uint32_t omitted_unlock_requirements = 0;
    // These three families are consumed but not published by this projection.
    std::uint32_t source_potion_recipes = 0;
    std::uint32_t source_container_recipes = 0;
    std::uint32_t source_reducers = 0;
};

namespace detail {

class P671CraftingDataWriter {
public:
    explicit P671CraftingDataWriter(const P671CraftingIdentities& identities) : identities_(identities) {}

    void BeginFamily(std::uint32_t, std::uint32_t count, std::string_view) {
        diagnostics.source_recipes += count;
    }

    void BeginRecipe(std::uint32_t tag) {
        keep_ = tag == 0 || tag == 1;
        shaped_ = tag == 1;
        after_unlock_ = false;
        had_unlock_ = false;
        has_named_input_ = false;
        fields_through_station_ = 0;
        recipe_ = P2225InventoryWriter{};
        if (keep_) recipe_.var32(tag << 1); // Recipe tag is a signed varint in the legacy vector.
    }

    void RecipeName(std::string_view name) {
        if (name.empty()) keep_ = false;
    }

    void Raw(std::string_view bytes) {
        if (!keep_) return;
        if (fields_through_station_ != 0 && --fields_through_station_ == 0) {
            P2225InventoryCursor station(bytes);
            const auto name = station.slice();
            if (!station.finished() || (name != "crafting_table" &&
                (shaped_ || (name != "stonecutter" && name != "cartography_table")))) {
                keep_ = false;
                return;
            }
        }
        if (after_unlock_) {
            // The shared reader calls Raw once more after the unlock header
            // and any unlock ingredients: this is the original recipe ID.
            P2225InventoryCursor id(bytes);
            if (id.var32() == 0 || !id.finished()) {
                keep_ = false;
                return;
            }
        }
        recipe_.append(bytes);
    }

    void Grid(std::int32_t width, std::int32_t height, std::string_view dimensions,
              std::uint32_t, std::string_view) {
        if (width > 3 || height > 3) keep_ = false;
        Raw(dimensions); // 671 derives the ingredient count from the grid.
    }

    void IngredientList(std::uint32_t count, std::string_view bytes) {
        if (after_unlock_) return;
        if (count == 0 || count > 9) keep_ = false;
        Raw(bytes);
    }

    void Outputs(std::uint32_t count, std::string_view bytes) {
        if (count == 0) keep_ = false;
        Raw(bytes);
        // After all Item callbacks, the next two Raw fields are UUID and station.
        fields_through_station_ = 2;
    }

    void Ingredient(const P2225IngredientView& input) {
        if (!keep_ || after_unlock_) return;
        if (input.kind == P2225IngredientKind::Empty && shaped_ && input.metadata == 32767) {
            recipe_.zero(); // Invalid descriptor denotes a blank grid slot.
        } else if (input.kind == P2225IngredientKind::Named && !input.value.empty() &&
                   input.count > 0 && identities_.ingredient) {
            const auto item = identities_.ingredient(identities_.context, input.value, input.metadata);
            if (!item || item->id == 0) {
                keep_ = false;
                return;
            }
            has_named_input_ = true;
            recipe_.one(); // Numeric default descriptor.
            AppendInt16(item->id);
            AppendInt16(item->metadata);
        } else {
            // Do not assume tag membership or MoLang semantics survived.
            keep_ = false;
            return;
        }
        recipe_.append(input.count_bytes);
    }

    void Item(const P2225ItemView& source) {
        if (!keep_) return;
        // The old ordinary Item extra section is a zero short (no NBT)
        // followed by two empty uint32-length lists. Decline opaque variants.
        constexpr std::string_view plain("\0\0\0\0\0\0\0\0\0\0", 10);
        if (source.item_id == 0 || source.count == 0 || source.user_data != plain || !identities_.plain_output) {
            keep_ = false;
            return;
        }
        const auto item = identities_.plain_output(identities_.context, source);
        if (!item || item->id == 0 || (source.block_network_id == 0) != (item->block_network_id == 0)) {
            keep_ = false;
            return;
        }
        recipe_.var32(Zigzag(static_cast<std::uint32_t>(item->id)));
        recipe_.append(source.count_and_metadata_bytes.substr(0, 2));
        recipe_.var32(item->metadata);
        recipe_.var32(Zigzag(item->block_network_id));
        recipe_.append(source.user_data_bytes);
    }

    void UnlockHeader(const P2225CraftingUnlockView& unlock) {
        // The validated native unlock section is consumed by the source
        // reader but has no field in either 671 shaped or shapeless recipes.
        after_unlock_ = true;
        had_unlock_ = unlock.present;
    }

    bool EndRecipe() {
        if (!keep_ || !has_named_input_) return true;
        std::string bytes;
        const auto status = recipe_.finish(bytes);
        if (status != P2225InventoryConversionStatus::Converted) {
            too_large = true;
        } else {
            recipes.append(bytes);
            ++diagnostics.retained_recipes;
            if (had_unlock_) ++diagnostics.omitted_unlock_requirements;
        }
        // Do not hide a malformed later recipe after a bounded write failed.
        return true;
    }

    void BeginTail() {}
    void TailVector(unsigned fields, std::uint32_t count, std::string_view) {
        if (fields == 6) diagnostics.source_potion_recipes = count;
        else diagnostics.source_container_recipes = count;
    }
    void TailTuple(unsigned, const std::array<std::int32_t, 6>&, std::string_view) {}
    void Reducers(std::uint32_t count, std::string_view) { diagnostics.source_reducers = count; }
    void ReducerInput(std::int32_t, std::string_view, std::uint32_t, std::string_view) {}
    void ReducerOutput(std::int32_t, std::int32_t, std::string_view) {}
    void Clear(bool clear, std::string_view) { clear_recipes = clear; }
    void EndTail(std::string_view) {}

    P671CraftingDataDiagnostics diagnostics;
    P2225InventoryWriter recipes;
    bool clear_recipes = false;
    bool too_large = false;

private:
    static std::uint32_t Zigzag(std::uint32_t bits) { return (bits << 1) ^ (0U - (bits >> 31)); }

    void AppendInt16(std::int16_t value) {
        const auto bits = static_cast<std::uint16_t>(value);
        const char bytes[]{static_cast<char>(bits), static_cast<char>(bits >> 8)};
        recipe_.append(std::string_view(bytes, sizeof bytes));
    }

    const P671CraftingIdentities& identities_;
    P2225InventoryWriter recipe_;
    bool keep_ = false;
    bool shaped_ = false;
    bool after_unlock_ = false;
    bool had_unlock_ = false;
    bool has_named_input_ = false;
    unsigned fields_through_station_ = 0;
};

} // namespace detail

// An outbound packet-body projection, not registration or recipe-request
// support. Existing native recipe IDs are preserved, never reassigned.
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225CraftingDataToP671(
    std::string_view body, const P671CraftingIdentities& identities, std::string& output,
    P671CraftingDataDiagnostics* diagnostics = nullptr) {
    using Status = P2225InventoryConversionStatus;
    if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
    detail::P2225InventoryCursor cursor(body);
    detail::P671CraftingDataWriter visitor(identities);
    const auto read = ReadP2225CraftingData(cursor, visitor);
    if (read == P2225CraftingReadStatus::Malformed) return Status::Malformed;
    if (read != P2225CraftingReadStatus::Complete) return Status::Unsupported;
    if (visitor.too_large) return Status::TooLarge;
    const auto& counts = visitor.diagnostics;
    // Do not replace a nonempty native directory with a synthetic empty reset.
    if (visitor.clear_recipes && counts.retained_recipes == 0 &&
        (counts.source_recipes || counts.source_potion_recipes || counts.source_container_recipes ||
         counts.source_reducers)) {
        return Status::Unsupported;
    }
    std::string recipes;
    const auto written = visitor.recipes.finish(recipes);
    if (written != Status::Converted) return written;

    detail::P2225InventoryWriter target;
    target.var32(counts.retained_recipes);
    target.append(recipes);
    target.append(std::string_view("\0\0\0", 3)); // Unsupported potion/container/reducer vectors.
    if (visitor.clear_recipes) target.one();
    else target.zero();
    const auto status = target.finish(output);
    if (status == Status::Converted && diagnostics) *diagnostics = counts;
    return status;
}

} // namespace magicstar::packet_adapters
