#include "MagicStar/Translation/Catalog.h"
#include "MagicStar/Common/PacketCursor.h"

#include "MagicStar/PacketAdapters/P975/P975Catalogs.h"
#include "MagicStar/Registries/Items120.h"

namespace magicstar::translation {
using namespace packet_adapters;
namespace {
using Writer = detail::P2225InventoryWriter;
using Cursor = detail::P2225InventoryCursor;
using Status = P2225InventoryConversionStatus;

constexpr CatalogWire layout(int protocol) {
    return protocol >= 2168 ? CatalogWire::Grouped : CatalogWire::Classic;
}

void byte(Writer& writer, std::uint8_t value) {
    const char b = static_cast<char>(value);
    writer.append({&b, 1});
}
void text(Writer& writer, std::string_view value) {
    writer.var32(static_cast<std::uint32_t>(value.size()));
    writer.append(value);
}

struct CatalogItems {
    Exchange exchange;
    int target;

    void air(Writer& writer) const {
        if (target <= 1001) writer.zero();
        else writer.append(std::string_view("\0\0\0\0\0\0", 6));
    }
    bool write(Writer& writer, const P2225ItemView& item) const {
        if (!item.item_id) {
            if (item.count || item.metadata || item.block_network_id || !item.user_data.empty()) return false;
            air(writer);
            return true;
        }
        const auto identity = exchange.stack(item.item_id, item.metadata, std::bit_cast<std::uint32_t>(item.block_network_id));
        if (!identity || !item.count) return false;
        detail::P975Signed32(writer, identity->item);
        if (identity->aux) {
            writer.append(item.count_and_metadata_bytes.substr(0, 2));
            writer.var32(*identity->aux);
        } else writer.append(item.count_and_metadata_bytes);
        detail::P975Signed32(writer, std::bit_cast<std::int32_t>(identity->block));
        writer.append(item.user_data_bytes);
        return true;
    }
};

struct Creative {
    CatalogItems items;
    Directory& index;
    Writer output;
    Writer entries;
    std::uint32_t groups{};
    bool invalid{};

    void BeginGroups(std::uint32_t count, std::string_view) {
        groups = count;
        if (items.target >= 776) output.var32(count);
    }
    void Group(const detail::P2225CreativeGroupView& group) {
        if (group.category > 6) invalid = true;
        if (items.target < 776) return;
        byte(output, group.category);
        if (items.target <= 1001) output.append(std::string_view("\0\0\0", 3));
        output.append(group.name_bytes);
        if (!items.write(output, group.icon)) items.air(output);
    }
    void BeginEntries(std::uint32_t count, std::string_view) {
        if (count > 65536) invalid = true;
    }
    void Entry(const detail::P2225CreativeEntryView& entry) {
        if (!entry.creative_network_id || entry.group_index >= groups || !entry.item.item_id) invalid = true;
        if (invalid) return;
        Writer item;
        if (!items.write(item, entry.item)) return;
        std::string row;
        if (item.finish(row) != Status::Converted) { invalid = true; return; }
        index.networkIds.push_back(entry.creative_network_id);
        entries.append(entry.creative_network_id_bytes);
        entries.append(row);
        if (items.target >= 776) entries.append(entry.group_index_bytes);
    }
    bool finish(std::string& body) {
        if (invalid) return false;
        output.var32(static_cast<std::uint32_t>(index.networkIds.size()));
        detail::P975CatalogAppend(entries, output, invalid);
        return !invalid && output.finish(body) == Status::Converted;
    }
};

class Recipes : public detail::RecipeTail<ItemTable> {
    CatalogItems items;
    Directory& index;
    std::shared_ptr<P975RecipeCatalog> names = std::make_shared<P975RecipeCatalog>();
    std::array<Writer, 10> families;
    std::array<std::uint32_t, 10> counts{};
    Writer recipe;
    std::string_view name;
    std::uint32_t family{};
    std::uint32_t networkId{};
    bool unavailable{};
    bool skipUnlock{};

    bool grouped() const { return items.target >= 2168; }

    void ingredient(P2225IngredientKind kind, std::string_view value, std::int32_t metadata, std::int32_t count) {
        if (skipUnlock || unavailable) return;
        if (kind == P2225IngredientKind::Empty) {
            recipe.zero();
            if (grouped()) detail::P975Signed32(recipe, 32767);
        } else if (kind == P2225IngredientKind::Named) {
            const auto* fact = detail::P975CatalogRecipeName(value, metadata);
            if (!fact) { unavailable = true; return; }
            auto id = binding_.TargetIdForName(fact->name);
            if (!id && items.target <= 671 && (metadata == 0 || metadata == 32767)) {
                for (int aux = 0; aux < static_cast<int>(std::size(skulls120)); ++aux) {
                    const auto& skull = skulls120[aux];
                    if (skull.name != fact->name || !binding_.KnowsHostId(skull.id)) continue;
                    id = binding_.announcedId("minecraft:skull");
                    metadata = aux;
                    break;
                }
            }
            if (const auto* variant = BlockItem120::fromHost(items.target, fact->source_id);
                variant && variant->ingredient >= 0) {
                if (variant->name != fact->name || !binding_.KnowsHostId(variant->hostId) ||
                    (metadata != 0 && metadata != 32767)) {
                    unavailable = true;
                    return;
                }
                // A wildcard for one modern species must not select every
                // species sharing its legacy item ID.
                id = variant->clientId;
                metadata = variant->ingredient;
            }
            if (!id || metadata < -32768 || metadata > 32767) { unavailable = true; return; }
            recipe.one();
            if (grouped()) {
                text(recipe, "name");
                text(recipe, fact->name);
                detail::P975Signed32(recipe, metadata);
            } else {
                detail::P975Fixed16(recipe, *id);
                detail::P975Fixed16(recipe, static_cast<std::int16_t>(metadata));
            }
        } else if (kind == P2225IngredientKind::ItemTag) {
            if (grouped()) { recipe.one(); text(recipe, "item_tag"); }
            else byte(recipe, 3);
            text(recipe, value);
            if (grouped()) detail::P975Signed32(recipe, metadata);
            else if (metadata != 32767) unavailable = true;
        } else {
            if (grouped()) { recipe.one(); text(recipe, "molang"); }
            else byte(recipe, 2);
            text(recipe, value);
            if (grouped()) detail::P975Fixed16(recipe, static_cast<std::int16_t>(metadata));
            else if (metadata < 0 || metadata > 255) unavailable = true;
            else byte(recipe, static_cast<std::uint8_t>(metadata));
        }
        detail::P975Signed32(recipe, count);
    }

public:
    Recipes(CatalogItems target, Directory& directory)
        : RecipeTail(target.exchange.items), items(target), index(directory) {}

    void BeginFamily(std::uint32_t, std::uint32_t count, std::string_view) {
        if (count > 65536 || diagnostics.source_recipes > 65536 - count) too_large = true;
        else diagnostics.source_recipes += count;
    }
    void BeginRecipe(std::uint32_t tag) {
        family = tag;
        recipe = {};
        networkId = 0;
        name = {};
        unavailable = false;
        skipUnlock = false;
        if (!grouped()) detail::P975Signed32(recipe, tag);
    }
    void RecipeName(std::string_view value) {
        name = value;
        if (items.target == 800 && name.starts_with("harness_color_")) unavailable = true;
    }
    void NetworkId(std::uint32_t id) { networkId = id; }
    void Station(std::uint32_t tag, std::string_view station) {
        if (items.target > 860) return;
        if (tag == 8 || tag == 9) {
            if (station != "smithing_table") unavailable = true;
        } else if (station != "crafting_table" &&
                   !(tag == 0 && (station == "stonecutter" || station == "cartography_table"))) unavailable = true;
    }
    void Raw(std::string_view bytes) { if (!unavailable) recipe.append(bytes); }
    void Symmetry(std::string_view flag) {
        if (items.target >= 671) Raw(flag);
    }
    void Grid(std::int32_t, std::int32_t, std::string_view dimensions, std::uint32_t count, std::string_view) {
        Raw(dimensions);
        if (grouped()) recipe.var32(count);
    }
    void IngredientList(std::uint32_t n, std::string_view) { if (!skipUnlock) recipe.var32(n); }
    void Outputs(std::uint32_t n, std::string_view) { recipe.var32(n); }
    void Item(const P2225ItemView& item) { if (!items.write(recipe, item)) unavailable = true; }

    void ClassicIngredient(std::uint8_t type, std::int16_t id, std::string_view value,
                           std::int32_t metadata, std::int32_t count) {
        using Kind = P2225IngredientKind;
        if (skipUnlock || unavailable) return;
        if (type == 5) {
            // A complex alias can expand to several materials. Never guess a
            // single ingredient on a wire without an alias descriptor.
            if (grouped()) { unavailable = true; return; }
            byte(recipe, type);
            text(recipe, value);
            detail::P975Signed32(recipe, count);
            return;
        }
        if (type == 1 && id) {
            const auto source = binding_.FindName(id);
            if (!source) { unavailable = true; return; }
            value = *source;
        }
        const auto kind = !type || (type == 1 && !id) ? Kind::Empty :
            type == 2 ? Kind::Molang : type == 3 ? Kind::ItemTag : Kind::Named;
        ingredient(kind, value, metadata, count);
    }
    void Ingredient(const P2225IngredientView& source) {
        const auto metadata = source.kind == P2225IngredientKind::Molang
            ? static_cast<std::int32_t>(detail::PacketCursor(source.molang_version).little16()) : source.metadata;
        ingredient(source.kind, source.value, metadata, source.count);
    }
    void UnlockHeader(const P2225CraftingUnlockView& unlock) {
        const auto layout = wire_layout::forProtocol(items.target).recipeUnlock;
        skipUnlock = layout == wire_layout::RecipeUnlock::None ||
                     (family == 5 && layout == wire_layout::RecipeUnlock::ExceptFamily5);
        if (skipUnlock) return;
        if (grouped()) {
            byte(recipe, unlock.present);
            if (unlock.present) {
                detail::P975Signed32(recipe, unlock.context);
                byte(recipe, unlock.has_ingredients);
            }
        } else if (unlock.present) byte(recipe, static_cast<std::uint8_t>(unlock.context));
        else unavailable = true;
    }
    bool EndRecipe() {
        if (!networkId || too_large) return false;
        if (unavailable) return true;
        if (!names->Insert(name)) return false;
        index.networkIds.push_back(networkId);
        const auto slot = grouped() ? family : 0U;
        ++counts[slot];
        detail::P975CatalogAppend(recipe, families[slot], too_large);
        return !too_large;
    }
    bool finish(const Directory* previous, std::string& body) {
        if (unsupported || too_large) return false;
        Writer output;
        for (auto familyId : detail::recipeFamilies) {
            auto slot = grouped() ? familyId : 0U;
            output.var32(counts[slot]);
            detail::P975CatalogAppend(families[slot], output, too_large);
            if (!grouped()) break;
        }
        detail::P975CatalogAppend(tail, output, too_large);
        if (!clears_catalog && previous) {
            if (!previous->recipes || !names->Append(*previous->recipes)) return false;
            index.networkIds.insert(index.networkIds.end(), previous->networkIds.begin(), previous->networkIds.end());
        }
        index.recipes = std::move(names);
        return !too_large && output.finish(body) == Status::Converted;
    }
};
} // namespace

CatalogPublication catalogs(Route route, Frame packet, Exchange exchange, const Directory* previous) {
    if (packet.body.size() > kP2225InventoryBodyBudget) return {{Action::Malformed}};
    auto directory = std::make_shared<Directory>();
    const CatalogItems items{exchange, route.client};
    Cursor cursor(packet.body);
    std::string body;
    if (packet.id == 145) {
        Creative writer{items, *directory, {}, {}};
        if (!detail::ReadP2225CreativeContent(cursor, writer, layout(route.host))) return {{Action::Malformed}};
        if (!writer.finish(body)) return {{Action::Unsupported}};
    } else if (packet.id == 52) {
        Recipes writer(items, *directory);
        const auto read = route.host <= 1001
            ? detail::P2225CraftingSourceReader<Recipes, CatalogWire::Classic>(cursor, writer).Read()
            : ReadP2225CraftingData(cursor, writer);
        if (read == P2225CraftingReadStatus::Malformed) return {{Action::Malformed}};
        if (read != P2225CraftingReadStatus::Complete || !writer.finish(previous, body))
            return {{Action::Unsupported}};
    } else return {{Action::Unsupported}};
    auto& ids = directory->networkIds;
    std::ranges::sort(ids);
    if (ids.size() > 65536 || std::ranges::adjacent_find(ids) != ids.end()) return {{Action::Malformed}};
    if (body == packet.body) return {{Action::Pass}, std::move(directory)};
    return {Delivery::replace(packet.id, body), std::move(directory)};
}

Delivery unlocks(std::string_view body, const Directory* recipes) {
    if (!recipes || !recipes->recipes) return {Action::Omit};
    std::string converted;
    if (ConvertP2225RecipeUnlocksToP975(body, *recipes->recipes, converted) != Status::Converted)
        return {Action::Malformed};
    if (converted == body) return {Action::Pass};
    return Delivery::replace(199, converted);
}
} // namespace magicstar::translation
