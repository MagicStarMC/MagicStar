#include "MagicStar/PacketAdapters/P2193/P2193GearContent.h"
#include "MagicStar/PacketAdapters/P121/P121Trade.h"

#include <array>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace packet_adapters;
using namespace std::string_view_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void appendString(std::string& bytes, std::string_view value) {
    wire::appendVarUInt32(bytes, static_cast<std::uint32_t>(value.size()));
    bytes.append(value);
}

void appendField(std::string& bytes, char type, std::string_view key) {
    bytes.push_back(type);
    appendString(bytes, key);
}

std::optional<std::string> fixtureDigest(std::string_view bytes) {
    std::size_t offset = 0;
    const auto count = wire::readVarUInt<std::uint32_t>(bytes, offset);
    if (count == detail::kP2193SourceItemCount) return std::string(detail::kP2193CanonicalSourceItemsSha256);
    if (count == detail::kP2193ItemOrder.size()) return std::string(detail::kP2193TargetItemsSha256);
    return std::nullopt;
}

using RegistryName = std::pair<std::int16_t, std::string_view>;

P2193PreparedItemRegistry fixtureRegistry(std::span<const RegistryName> names) {
    std::string bytes;
    wire::appendVarUInt32(bytes, detail::kP2193SourceItemCount);
    auto append_item = [&](std::int16_t id) {
        const auto it = std::ranges::find(names, id, &RegistryName::first);
        if (it != names.end()) appendString(bytes, it->second);
        else appendString(bytes, "fixture:" + std::to_string(id));
        const auto bits = static_cast<std::uint16_t>(id);
        bytes.push_back(static_cast<char>(bits & 0xffU));
        bytes.push_back(static_cast<char>(bits >> 8));
        bytes.append("\0\0\x0a\0\0"sv);
    };
    for (auto id : detail::kP2193ItemOrder) append_item(id);
    for (auto id : std::array<std::int16_t, 4>{791, -1248, -1251, -1247}) append_item(id);
    P2193PreparedItemRegistry registry;
    require(PrepareP2193ItemRegistry(bytes, fixtureDigest, registry) == ItemRegistryStatus::Converted && registry.binding,
            "prepare 2193 gear item names");
    return registry;
}

std::string tradeItem(std::string_view name, std::uint16_t metadata, std::string_view block = {}) {
    std::string item;
    appendField(item, 8, "Name");
    appendString(item, name);
    appendField(item, 1, "Count");
    item.push_back(1);
    appendField(item, 2, "Damage");
    item.push_back(static_cast<char>(metadata & 0xffU));
    item.push_back(static_cast<char>(metadata >> 8));
    if (!block.empty()) {
        appendField(item, 10, "Block");
        item.append(block);
    }
    item.push_back(0);
    return item;
}

std::string tradeBlock(std::string_view name, std::span<const std::string_view> properties = {}) {
    std::string block;
    appendField(block, 8, "name");
    appendString(block, name);
    appendField(block, 10, "states");
    for (auto property : properties) {
        appendField(block, 1, property);
        block.push_back(0);
    }
    block.push_back(0);
    appendField(block, 3, "version");
    wire::appendVarUInt32(block, 18168865U << 1);
    block.push_back(0);
    return block;
}

std::string trade(std::string_view sale) {
    std::string body("\x07\x0f\x06\x04\xf5\x01\x80\x02"sv);
    appendString(body, "Villager");
    body.append("\1\1\x0a\0"sv);
    appendField(body, 9, "Recipes");
    body.append("\x0a\x02"sv); // One offer compound
    appendField(body, 10, "buyA");
    body.append(tradeItem("minecraft:emerald", 0));
    appendField(body, 3, "netId");
    wire::appendVarUInt32(body, 304170226U << 1);
    appendField(body, 10, "sell");
    body.append(sale);
    body.append("\0\0"sv);
    return body;
}

} // namespace

void runP2193GearContentTests() {
    constexpr RegistryName names[] = {
        {374, "minecraft:saddle"}, {523, "minecraft:emerald"}, {1, "minecraft:stone"},
        {430, "minecraft:potion"}, {303, "minecraft:arrow"}, {240, "minecraft:chorus_plant"},
        {709, "minecraft:wayfinder_armor_trim_smithing_template"}, {624, "minecraft:netherite_ingot"},
        {791, "minecraft:frostbite_spawn_egg"},
    };
    const auto registry = fixtureRegistry(names);
    const auto& binding = *registry.binding;
    const auto stone = trade(tradeItem("minecraft:stone", 0, tradeBlock("minecraft:stone")));
    require(ValidateP2193UpdateTrade(stone, binding), "same-state block trade keeps the server offer");
    for (const auto [protocol, palette] : {std::pair{685, 18153475U}, {712, 18158598U}, {729, 18161159U},
                                          {748, 18163713U}, {766, 18163713U}}) {
        std::string expected = stone, version, native, output;
        wire::appendVarUInt32(native, 18168865U << 1);
        wire::appendVarUInt32(version, palette << 1);
        expected.replace(expected.find(native), native.size(), version);
        require(ConvertEarlyP121Trade(protocol, stone, output, binding, ProjectP2225BlockNetworkIdToP2193) &&
                output == expected, "trade must change only the block version");
        require(!ConvertEarlyP121Trade(protocol, stone + '\0', output, binding, ProjectP2225BlockNetworkIdToP2193) &&
                output == expected, "malformed trade published a partial output");
    }
    require(!ValidateP2193UpdateTrade(stone + '\0', binding), "trailing trade NBT bytes");
    require(!ValidateP2193UpdateTrade(trade(tradeItem("minecraft:frostbite_spawn_egg", 0)), binding),
            "source-only offer must decline the whole trade window");
    require(!ValidateP2193UpdateTrade(trade(tradeItem("minecraft:potion", 47)), binding) &&
                !ValidateP2193UpdateTrade(trade(tradeItem("minecraft:arrow", 49)), binding),
            "shared names do not authorize source-only potion variants");
    require(!ValidateP2193UpdateTrade(trade(tradeItem("minecraft:stone", 0, tradeBlock("minecraft:granite"))), binding),
            "block item state must belong to the item claim");
    constexpr std::string_view chorus_properties[] = {
        "minecraft:connection_down", "minecraft:connection_east", "minecraft:connection_north",
        "minecraft:connection_south", "minecraft:connection_up", "minecraft:connection_west",
    };
    require(ProjectP2225BlockNetworkIdToP2193(608930726U) == 2740383245U &&
                !ValidateP2193UpdateTrade(trade(tradeItem("minecraft:chorus_plant", 0,
                                                        tradeBlock("minecraft:chorus_plant", chorus_properties))), binding),
            "changed same-name block states cannot be preserved as 2193 item NBT");

    // Pinned saddle window from the native equipment cross-read fixtures.
    constexpr auto equipment =
        "\x01\x0c\0\xf9\xff\xff\xff\x1f\x0a\0\x09\x05slots\x0a\x02"
        "\x09\x0d" "acceptedItems\x0a\x02\x0a\x08slotItem\x02\x03" "Aux\xff\x7f\x08\x04Name"
        "\x10minecraft:saddle\0\0\x0a\x04item\x02\x03" "Aux\xff\x7f\x08\x04Name"
        "\x10minecraft:saddle\0\x03\x0aslotNumber\0\0\0"sv;
    require(ValidateP2193UpdateEquip(equipment, binding), "the native signed mount ID passes through");
    const auto without_saddle = fixtureRegistry(std::span(names).subspan(1));
    require(!ValidateP2193UpdateEquip(equipment, *without_saddle.binding), "equipment requires a published item identity");
    require(!ValidateP2193UpdateEquip(equipment.substr(0, equipment.size() - 1), binding), "truncated equipment NBT");

    std::string trim(1, '\1');
    appendString(trim, "minecraft:wayfinder_armor_trim_smithing_template");
    appendString(trim, "wayfinder");
    trim.push_back('\1');
    appendString(trim, "netherite");
    appendString(trim, "\xc2\xa7j");
    appendString(trim, "minecraft:netherite_ingot");
    require(ValidateP2193TrimData(trim, binding), "pattern then material name order");
    require(!ValidateP2193TrimData(trim + '\0', binding), "trailing trim directory bytes");
    trim.back() = 'x';
    require(!ValidateP2193TrimData(trim, binding), "trim material absent from target items");

    require(ValidateP2193OpenSign("\xc7\x01\x7f\x18\0"sv) &&
                ValidateP2193OpenSign("\xc7\x01\x7f\x18\1"sv), "both native sign faces at a negative Y");
    require(!ValidateP2193OpenSign("\xc7\x01\x7f\x18\2"sv), "sign side uses canonical bool");
    require(ValidateP2193FurnaceOptions("\x03\x0a\x01\x04"sv), "native smoker options enum boundaries");
    require(!ValidateP2193FurnaceOptions("\x04\x0a\x01\x04"sv) &&
                !ValidateP2193FurnaceOptions("\x03\x01\x01\x04"sv) &&
                !ValidateP2193FurnaceOptions("\x03\x0a\x02\x04"sv) &&
                !ValidateP2193FurnaceOptions("\x03\x0a\x01\x06"sv), "invalid furnace enums and bool");
}

} // namespace magicstar::tests
