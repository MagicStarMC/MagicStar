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
    const auto source = "\x02\0\x05\x01\x01\x1d\0\x01\x07\x07\x02\x01\x12\x01" "a\x01\x01" "b\x02\x02\x07\0"s;
    for (int protocol : {685, 686, 712, 729, 748, 766}) {
        auto expected = "\x02\0\x05\x01\x1d"s;
        if (protocol >= 729) expected.push_back('\0');
        expected += "\x01\x07\x07\x02\x12"s;
        if (protocol >= 766) expected += "\x01" "a"s;
        expected += "\x01" "b\x02"s;
        expected.push_back(protocol <= 686 ? '\x01' : '\x02');
        expected.push_back('\x07');
        std::string output;
        require(ConvertP2225ItemStackResponseToEarlyP121(protocol, source, output) == Status::Converted &&
                output == expected, "old stack response container, status, or filtered name layout differs");
        require(ConvertP2225ItemStackResponseToEarlyP121(protocol, std::string_view(source).substr(0, source.size() - 1),
                output) == Status::Malformed && output == expected, "truncated stack response was accepted");
    }
}
} // namespace

void RunP121InventoryWave3Tests() {
    checkInventory();
    checkCreative();
    checkRedSandItem();
    checkStackResponse();
}
} // namespace magicstar::tests
