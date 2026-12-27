#include "MagicStar/PacketAdapters/P944/P944Inventory.h"
#include "MagicStar/PacketAdapters/P975/P975Catalogs.h"
#include "MagicStar/PacketAdapters/P975/P975Item.h"

#include <stdexcept>

namespace magicstar::tests {
namespace {
using namespace packet_adapters;
using namespace std::string_literals;
using Status = P944InventoryStatus;
constexpr auto kLegacy = Legacy924Or944::P924;
const auto kNativeAir = std::string(8, '\0');

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkInventory() {
    P2225ItemInstanceNewView litter{};
    litter.item_id = -1026;
    litter.count = 1;
    litter.block_network_id = 2202755068U;
    require(detail::NeedsP121LeafLitterDisplay(litter, 712) && detail::NeedsP121LeafLitterDisplay(litter, 729) &&
            detail::NeedsP121LeafLitterDisplay(litter, 685) && detail::NeedsP121LeafLitterDisplay(litter, 748) &&
            detail::NeedsP121LeafLitterDisplay(litter, 766) && detail::NeedsP121LeafLitterDisplay(litter, 776) &&
            !detail::NeedsP121LeafLitterDisplay(litter, 786) &&
            !detail::WriteP944ItemInstance(litter, nullptr),
            "leaf litter display must stay bound to verified clients");
    litter.block_network_id = 0x80310e21U;
    require(!detail::NeedsP121LeafLitterDisplay(litter, 712), "leaf litter accepted a stone identity");
    const auto content = "\x00\x01"s + kNativeAir + "\x1d\0"s + kNativeAir;
    const auto slot = "\x00\x07\x01\x1d\0\x01"s + kNativeAir + kNativeAir;
    for (int protocol : {685, 686, 712, 729, 748, 766, 776, 924}) {
        std::string output;
        const auto extra = protocol <= 686 ? ""s : protocol == 712 ? "\0"s : "\x1d\0\0"s;
        require(ConvertP2225InventoryContentToP944(content, output, nullptr, kLegacy, protocol) == Status::Converted &&
                output == "\0\x01\0"s + extra, "old inventory content layout differs");
        require(ConvertP2225InventorySlotToP944(slot, output, nullptr, kLegacy, protocol) == Status::Converted &&
                output == "\0\x07"s + extra + '\0', "old inventory slot layout differs");
        output = "unchanged";
        require(ConvertP2225InventoryContentToP944(std::string_view(content).substr(0, content.size() - 1),
                output, nullptr, kLegacy, protocol) == Status::Malformed && output == "unchanged",
                "truncated storage was accepted in a snapshot");
        require(ConvertP2225InventorySlotToP944(slot + '\0', output, nullptr, kLegacy, protocol) == Status::Malformed &&
                output == "unchanged", "trailing source inventory bytes were accepted");
    }

    const auto dynamic = "\x3f\x01\x82\0\0\0"s;
    const auto snapshot = "\0\x02"s + kNativeAir + kNativeAir + dynamic + kNativeAir;
    std::string output;
    require(ConvertP2225InventoryContentToP944(snapshot, output, nullptr, kLegacy, 712) == Status::Converted &&
            output == "\0\x02\0\0\x82\x01"s, "p712 dynamic window ID is not an unsigned VarInt");
    require(ConvertP2225InventoryContentToP944(snapshot, output, nullptr, kLegacy, 729) == Status::Converted &&
            output == "\0\x02\0\0"s + dynamic + '\x02', "p729 dynamic snapshot size was not projected");
    output = "unchanged";
    require(ConvertP2225InventoryContentToP944(snapshot, output, nullptr, kLegacy, 686) == Status::Unsupported &&
            output == "unchanged", "p686 accepted a dynamic container it cannot address");
    require(ConvertP2225InventorySlotToP944("\0\x07\x01"s + dynamic + '\0' + kNativeAir,
            output, nullptr, kLegacy, 729) == Status::Unsupported && output == "unchanged",
            "p729 guessed a dynamic container size from a standalone slot");

    auto item = kNativeAir;
    item[0] = item[2] = '\x01';
    const auto equipment = "\x01"s + kNativeAir + kNativeAir + kNativeAir + kNativeAir + item;
    require(ConvertP2225EquipmentToP944(32, equipment, output, nullptr, 686) == Status::Converted &&
            output == "\x01\0\0\0\0"s, "p686 armor retained the body item");
    output = "unchanged";
    require(ConvertP2225EquipmentToP944(32, equipment, output, nullptr, 712) == Status::Unsupported &&
            output == "unchanged", "p712 skipped the active, unmappable body item");
}

void checkCreative() {
    struct Binding {
        std::optional<int> TargetId(std::int32_t source) const {
            if (source == 883) return 285;
            return std::nullopt;
        }
    } binding;
    const auto project = [](std::uint32_t) { return std::optional<std::uint32_t>{}; };
    const auto apple = "\xe6\x0d\x01\0\0\0\0"s;
    const auto absent = "\x84\x0c\x01\0\0\0\0"s; // Known native item 770 without a legacy binding.
    const auto group = "\x01\x02\x01g"s + apple;
    const auto body = group + "\x03\x09"s + apple + "\0\x0a"s + absent + "\0\x13"s + apple + '\0';
    const auto legacyApple = "\xba\x04\x01\0\0\0\0"s;
    const auto expected = "\x02\x09"s + legacyApple + '\x13' + legacyApple;
    std::string output;
    P975CatalogDiagnostics diagnostics;
    require(ConvertP2225CreativeCatalogToEarlyP121(body, binding, output, project, &diagnostics) == Status::Converted &&
            output == expected && diagnostics.filtered_entries == 1,
            "old creative entries lost their item mapping or stable network IDs");
    require(ConvertP2225CreativeCatalogToEarlyP121(std::string_view(group).substr(0, group.size() - 1),
            binding, output, project) == Status::Malformed && output == expected,
            "old creative conversion accepted a truncated group icon");
    auto badGroup = body;
    badGroup.back() = '\x01';
    require(ConvertP2225CreativeCatalogToEarlyP121(badGroup, binding, output, project) == Status::Unsupported &&
            output == expected, "old creative conversion accepted an invalid group index");
    require(ConvertP2225CreativeCatalog(body, binding, output, project) == Status::Converted &&
            output == "\x01\x02\0\0\0\x01g"s + legacyApple + "\x02\x09"s + legacyApple +
                "\0\x13"s + legacyApple + '\0', "grouped creative layout changed");
}

void checkRecipeIngredients() {
    struct Binding {
        int version;
        int protocol() const { return version; }
        std::optional<std::int16_t> TargetId(std::int32_t source) const {
            if (source == 1) return -42;
            return std::nullopt;
        }
    };
    for (int protocol : {685, 686, 712, 729, 748, 766, 776, 786, 800, 818, 819, 827, 844, 859, 860, 898}) {
        const Binding binding{protocol};
        detail::P975CraftingWriter writer(binding, SelectLegacyBlockProjector(protocol), nullptr);
        writer.BeginRecipe(0);
        P2225IngredientView ingredient{};
        ingredient.kind = P2225IngredientKind::Named;
        ingredient.value = "minecraft:stone";
        ingredient.metadata = 32767;
        ingredient.count = 2;
        ingredient.count_bytes = "\4";
        writer.Ingredient(ingredient);
        writer.EndRecipe();
        std::string output;
        const auto expected = protocol <= 860 ? "\0\1\xd6\xff\xff\x7f\4"s :
                                               "\0\4\x0fminecraft:stone\xff\x7f\4"s;
        require(!writer.unsupported && writer.recipes.finish(output) == P2225InventoryConversionStatus::Converted &&
                output == expected, "recipe ingredient lost its target ID, wildcard metadata or count");

        const auto shapeless = [](char name, std::string_view station, char networkId) {
            auto recipe = "\1"s + name + "\1\1\4name\x0fminecraft:stone\0\2\1\2\1\0\0\0\0"s;
            recipe.append(16, '\0');
            recipe.push_back(static_cast<char>(station.size()));
            recipe.append(station);
            return recipe + "\0\1\2\0"s + networkId;
        };
        const auto source = "\0\4"s + shapeless('a', "furnace", 1) + shapeless('b', "crafting_table", 2) +
            shapeless('c', "deprecated", 3) + shapeless('d', "stonecutter", 4) + std::string(9, '\0') + '\1';
        P975CatalogDiagnostics diagnostics;
        P975RecipeCatalog catalog;
        const auto status = ConvertP2225CraftingCatalog(source, binding, output, SelectLegacyBlockProjector(protocol),
                                                        &diagnostics, &catalog);
        const bool early = protocol <= 860;
        require(status == P2225InventoryConversionStatus::Converted && diagnostics.source_recipes == 4 &&
                diagnostics.retained_recipes == (early ? 2U : 4U) && catalog.Contains("b") && catalog.Contains("d") &&
                catalog.Contains("a") == !early && catalog.Contains("c") == !early &&
                output.front() == (early ? 2 : 4) && output.ends_with("\4\0\0\0\1"s),
                "station filtering lost a recipe ID or left a stale unlock entry");

        if (protocol == 800 || protocol == 818) {
            auto harness = shapeless('h', "crafting_table", 5);
            const std::string name = "harness_color_0_1";
            harness.replace(0, 2, static_cast<char>(name.size()) + name);
            P975RecipeCatalog unlocks;
            const auto book = "\0\1"s + harness + std::string(9, '\0') + '\1';
            require(ConvertP2225CraftingCatalog(book, binding, output, SelectLegacyBlockProjector(protocol),
                                                nullptr, &unlocks) == P2225InventoryConversionStatus::Converted &&
                    unlocks.Contains(name) == (protocol == 818) && output.front() == (protocol == 818 ? 1 : 0),
                    "harness recipes must follow the stock recipe book, not registry presence");
        }

        auto box = shapeless('s', "crafting_table", 1);
        box.resize(box.size() - 4);
        // Stock 1.21.0.03, 1.21.20.03 and 1.21.30.03 put the network ID immediately after priority.
        box += "\1\0\1\1\1\4name\x0fminecraft:stone\0\2\x8a\x0f"s;
        const auto boxes = "\0\0\0\1"s + box + std::string(7, '\0') + '\1';
        require(ConvertP2225CraftingCatalog(boxes, binding, output, SelectLegacyBlockProjector(protocol)) ==
                    P2225InventoryConversionStatus::Converted &&
                output.starts_with("\1\x0a\1s"s) &&
                output.ends_with(protocol <= 729 ? "crafting_table\0\x8a\x0f\0\0\0\1"s :
                    early ? "crafting_table\0\0\1\1\xd6\xff\0\0\2\x8a\x0f\0\0\0\1"s :
                    "crafting_table\0\0\1\4\x0fminecraft:stone\0\0\2\x8a\x0f\0\0\0\1"s),
                "shulker dye recipe misaligned its network ID");
    }
}

void checkRedSandItem() {
    constexpr auto redSand = 0xa6ca8193U, nativeRedSand = 0xfc03c553U;
    for (int protocol : {685, 686, 712}) {
        const P975ItemResolvers resolver{{}, [protocol](std::int16_t id, std::uint32_t metadata, std::uint32_t block)
            -> std::optional<P975NativeItem> {
            const auto* alias = detail::FindP121SplitBlockItem(protocol, id, metadata, block);
            return alias ? std::optional(P975NativeItem{alias->sourceId, nativeRedSand}) : std::nullopt;
        }};
        for (const auto block : {redSand, 0U}) {
            // Stock 1.21.0 shows item 12 with metadata 0 and the red sand block hash.
            auto legacy = "\x18\x01\0\0\0"s;
            detail::AppendP944Signed(legacy, std::bit_cast<std::int32_t>(block));
            legacy.append("\x0a\0\0\0\0\0\0\0\0\0\0", 11);
            detail::P2225InventoryCursor input(legacy);
            P2225ItemInstanceNewView parsed;
            require(detail::ReadP944ItemInstance(input, parsed) && input.finished(), "red sand fixture is invalid");
            detail::P2225InventoryWriter writer;
            detail::WriteP2225ItemFromP975(parsed, writer, resolver, SelectLegacyBlockProjector(protocol));
            std::string output;
            const auto status = writer.finish(output);
            if (protocol == 712 || !block) {
                require(status == Status::Unsupported, "ambiguous sand stack accepted as red sand");
                continue;
            }
            detail::P2225InventoryCursor item(output);
            require(status == Status::Converted && ReadP2225ItemInstanceNew(item, parsed) && item.finished() &&
                    parsed.item_id == -949 && parsed.metadata == 0 && parsed.block_network_id == nativeRedSand,
                    "red sand could not be used with the original client's item identity");
        }
    }
}

void checkStackResponse() {
    // Stock BDS, one item from combined inventory slot 5 to the cursor.
    const auto take = "\1\0\5\1\2\x0c\0\1\5\5\5\1\2\0\0\0\x3b\0\1\0\0\1\1\4\0\0\0"s;
    const auto classic = "\1\0\5\2\x0c\0\1\5\5\5\2\0\0\0\x3b\0\1\0\0\1\4\0\0\0"s;
    const auto nested = "\1\0\5\1\1\2\x0c\0\1\5\5\5\1\1\2\0\0\0\x3b\0\1\0\0\1\1\1\4\0\0\0"s;
    const auto sample = [&](int protocol) -> const std::string& {
        if (protocol == 2168) return nested;
        if (protocol >= 2193) return take;
        return classic;
    };
    std::string projected;
    for (const int server : {975, 1001, 2168, 2193, 2225}) {
        const auto& packet = sample(server);
        for (const int client : {776, 786, 800, 818, 819, 827, 844, 859, 860, 898, 924, 944, 975, 1001, 2168,
                                 2193, 2225, 2259}) {
            require(translation::TranslateStackResponse(server, client, packet, projected) == Status::Converted &&
                    projected == sample(client), "cross-host stack response does not match native bytes");
        }
        for (std::size_t n = 0; n < packet.size(); ++n) {
            projected = "unchanged";
            require(translation::TranslateStackResponse(server, 712, std::string_view(packet).substr(0, n),
                        projected) == Status::Malformed && projected == "unchanged", "partial stack output");
        }
    }
    const auto checkTake = [&](int protocol, const std::string& stock) {
        for (const int server : {975, 1001, 2168, 2193, 2225})
            require(translation::TranslateStackResponse(server, protocol, sample(server), projected) == Status::Converted &&
                    projected == stock, "two-container stack response differs from stock BDS");
    };
    checkTake(686, "\1\0\5\2\x0c\1\5\5\5\2\0\0\x3b\1\0\0\1\4\0\0"s);
    checkTake(685, "\1\0\5\2\x0c\1\5\5\5\2\0\0\x3b\1\0\0\1\4\0\0"s);
    checkTake(712, "\1\0\5\2\x0c\0\0\0\0\1\5\5\5\2\0\0\x3b\0\0\0\0\1\0\0\1\4\0\0"s);
    for (int protocol : {729, 748})
        checkTake(protocol, "\1\0\5\2\x0c\0\1\5\5\5\2\0\0\x3b\0\1\0\0\1\4\0\0"s);
    checkTake(766, "\1\0\5\2\x0c\0\1\5\5\5\2\0\0\0\x3b\0\1\0\0\1\4\0\0\0"s);
    const auto dynamic = "\1\0\5\1\1\x3f\1\x78\x56\x34\x12\0"s;
    require(translation::TranslateStackResponse(2225, 712, dynamic, projected) == Status::Converted &&
            projected == "\1\0\5\1\x3f\x78\x56\x34\x12\0"s, "712 dynamic container ID changed");
    const auto source = "\x02\0\x05\x01\x01\x1d\0\x01\x07\x07\x02\x01\x12\x01" "a\x01\x01" "b\x02\x02\x07\0"s;
    for (int protocol : {685, 686, 712, 729, 748, 766}) {
        auto expected = "\x02\0\x05\x01\x1d"s;
        if (protocol == 712) expected.append(4, '\0');
        if (protocol >= 729) expected.push_back('\0');
        expected += "\x01\x07\x07\x02\x12"s;
        if (protocol >= 766) expected += "\x01" "a"s;
        expected += "\x01" "b\x02"s;
        expected.push_back(protocol <= 686 ? '\x01' : '\x02');
        expected.push_back('\x07');
        std::string output;
        require(translation::TranslateStackResponse(2225, protocol, source, output) == Status::Converted &&
                output == expected, "old stack response container, status, or filtered name layout differs");
        require(translation::TranslateStackResponse(2225, protocol, std::string_view(source).substr(0, source.size() - 1),
                output) == Status::Malformed && output == expected, "truncated stack response was accepted");
    }
}
} // namespace

void RunP121InventoryWave3Tests() {
    checkInventory();
    checkCreative();
    checkRecipeIngredients();
    checkRedSandItem();
    checkStackResponse();
}
} // namespace magicstar::tests
