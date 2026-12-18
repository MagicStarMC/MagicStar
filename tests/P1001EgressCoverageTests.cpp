#include "MagicStar/PacketAdapters/P1001/P1001ServerNotifications.h"
#include "MagicStar/PacketAdapters/Common/LegacyScoreboard.h"
#include "MagicStar/PacketAdapters/Common/LegacyMap.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

void requireP1001Egress(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

} // namespace

void runP1001EgressCoverageTests() {
    using namespace std::string_view_literals;
    using namespace packet_adapters;
    using Route = P1001NotificationRoute;
    using Status = P1001NotificationStatus;
    {
        std::vector<std::string> groups;
        using namespace std::string_literals;
        const auto change = "\3\20changefakeplayer\16\4test\5\0\0\0\1A"s;
        const auto remove = "\0\6remove\16\1\4test"s;
        requireP1001Egress(ProjectLegacyScores("\3"s + change + remove + change, groups) &&
            groups.size() == 3 && groups[0] == "\0\1\16\4test\5\0\0\0\3\1A"sv &&
            groups[1] == "\1\1\16\4test\0\0\0\0"sv && groups[2] == groups[0],
            "mixed scoreboard updates preserve order");
        requireP1001Egress(!ProjectLegacyScores("\2"s + change, groups) && groups.size() == 3,
            "truncated batch must not publish the first score");
        std::string body;
        requireP1001Egress(ProjectLegacyScoreIdentities("\0\1\16\1\124"sv, body) &&
            body == "\0\1\16\124"sv && !ProjectLegacyScoreIdentities("\0\1\16\0"sv, body),
            "score identity removes presence bit, requires ID on register");
        requireP1001Egress(ProjectLegacyMap(1001, "\2"s + std::string(14, 0), body) &&
            body == "\2\0\0\0\0\0\0"sv, "empty map flags");
        const auto texture = "\2\0\0\0\0\0\0\1\3\0\0\1\2\1\2\1\0\1\0\1\1\0\0\1\0"sv;
        requireP1001Egress(ProjectLegacyMap(819, texture, body) &&
            body == "\2\2\0\0\0\0\0\3\2\2\0\0\1\1"sv &&
            !ProjectLegacyMap(819, texture.substr(0, texture.size() - 1), body),
            "legacy pixel colour and texture flags");
        const auto prior = body;
        auto badTexture = std::string(texture);
        badTexture[12] = 4;  // 2 x 1 area with only one pixel.
        requireP1001Egress(!ProjectLegacyMap(819, badTexture, body) && body == prior,
            "a texture must cover exactly its declared pixel area");
        badTexture = texture;
        badTexture[16] = 1;  // Negative X offset.
        requireP1001Egress(!ProjectLegacyMap(819, badTexture, body) && body == prior,
            "reject texture outside the 128x128 map without publishing a partial body");
        badTexture.replace(16, 1, "\x80\x02"sv);  // X=128 with width 1.
        requireP1001Egress(!ProjectLegacyMap(819, badTexture, body) && body == prior,
            "a map update cannot overrun the right edge");
        badTexture.replace(16, 2, "\xfe\x01"sv);
        requireP1001Egress(ProjectLegacyMap(819, badTexture, body) &&
            body == "\2\2\0\0\0\0\0\3\2\2\xfe\x01\0\1\1"sv, "allow the final map column");
        const auto tracked = "\2\0\0\0\0\0\0\1\3\1\1\1\0\0\0\0\1\2\1\4\0\0\0\0\0\0"sv;
        requireP1001Egress(ProjectLegacyMap(944, tracked, body) &&
            body == "\2\4\0\0\0\0\0\3\1\1\0\0\0\2\1\4\0"sv &&
            ProjectLegacyMap(924, tracked, body) &&
            body == "\2\4\0\0\0\0\0\3\1\1\0\0\0\2\xff\xff\xff\xff\x0f\4\0"sv,
            "only pre-944 tracked blocks encode negative Y as unsigned");
        requireP1001Egress(ProjectLegacyScores("\2"s + change + change, groups) &&
            groups.size() == 1 && groups[0] == "\0\2\16\4test\5\0\0\0\3\1A\16\4test\5\0\0\0\3\1A"sv,
            "adjacent updates use a single scoreboard packet");
        const auto saved = groups;
        auto mixed = "\3"s + change + remove + change;
        for (std::size_t end = 0; end < mixed.size(); ++end)
            requireP1001Egress(!ProjectLegacyScores(std::string_view(mixed).substr(0, end), groups) &&
                groups == saved, "truncated mixed scores cannot publish a partial group");
    }
    const auto check = [](std::uint32_t id, std::string_view source, Status expected,
                          std::string_view projected = "sentinel") {
        std::string output = "sentinel";
        requireP1001Egress(PrepareP1001Notification(id, source, output) == expected && output == projected,
                          "p1001 egress status and output must agree with the fixture");
    };

    for (const auto id : {16U, 324U, 351U, 353U, 355U, 357U, 359U})
        requireP1001Egress(ClassifyP1001Notification(id) == Route::Omit, "absent or disabled retail notification");
    for (const auto id : {76U, 82U, 83U, 180U, 338U, 341U})
        requireP1001Egress(ClassifyP1001Notification(id) == Route::Bootstrap, "bootstrap ordering");
    {
        std::string target = "unchanged";
        auto marker = '\1' + std::string(27, '\0') + '\3';
        requireP1001Egress(PrepareP1001Notification(341, marker, target) == P1001NotificationStatus::Preserved &&
                           PrepareP1001Notification(341, marker + 'x', target) == P1001NotificationStatus::Rejected &&
                           target == "unchanged", "locator markers require complete records");
    }
    for (const auto id : {12U, 25U, 27U, 28U, 32U, 38U, 46U, 47U, 56U, 74U, 80U, 81U, 85U, 93U, 123U,
                          124U, 130U, 138U, 164U, 177U, 190U, 300U, 325U, 326U})
        requireP1001Egress(ClassifyP1001Notification(id) == Route::Play, "authenticated play route required");
    requireP1001Egress(ClassifyP1001Notification(352) == Route::Unrouted, "retain existing RecordStarted handling");
    check(38, "\0\0\1"sv, Status::Converted, "\0\0\2"sv);
    check(28, "\1\1\x4a\0\1\1\0\1"sv, Status::Preserved);
    check(28, "\1\1\x4c\0\1\1\0\1"sv, Status::Omitted);
    check(130, "\x25\0\0\0"sv, Status::Preserved);
    for (const auto invalid : {"\x26\0\0\0"sv, "\x25\0\0"sv, "\x25\0\0\0\0"sv, "\0\0\0\0"sv})
        check(130, invalid, Status::Omitted);
    check(80, ""sv, Status::Omitted);
    check(138, "\1\4wave\5\0\0\1"sv, Status::Preserved);
    check(138, "\1\4wave\5\0\0\0"sv, Status::Omitted);
    check(164, "\21cleardebugmarkers\0"sv, Status::Converted, "\21cleardebugmarkers"sv);
    {
        using namespace std::string_literals;
        const auto add = "\22adddebugmarkercube"s;
        const auto marker = "\1x"s + std::string(12, '\0');
        const auto duration = std::string(8, '\0');
        check(164, add + '\1' + marker + "\xff\0\xff\0"s + duration, Status::Converted,
              add + marker + "\0\0\x80\x3f\0\0\0\0\0\0\x80\x3f\0\0\0\0"s + duration);
        check(164, add + "\1\x81\x20"s + std::string(4097 + 24, '\0'), Status::Rejected);
    }
    check(325, "\0\0\2\16setintoverride\52\0\0\0"sv, Status::Converted, "\0\0\2\52\0\0\0"sv);
    check(325, "\0\0\3\20setfloatoverride\0\0\x80\x7f"sv, Status::Rejected);
    check(325, "\0\0\3\20setfloatoverride\0\0\x80\x3f"sv, Status::Converted, "\0\0\3\0\0\x80\x3f"sv);
    check(326, "\16\1\2"sv, Status::Converted, "\1\0\0\0\16"sv);
    check(326, "\16\0\2"sv, Status::Rejected);
    check(326, "\16\0\0\0\0\0\0\0\0\xc0\x7f\0\0\0\0"sv, Status::Rejected);
    check(326, "\16\0\0\0\0\0\0\0\0\x80\x3f\0\0\0\0"sv, Status::Converted,
        "\0\0\0\0\16\0\0\0\0\0\0\x80\x3f\0\0\0\0"sv);

    auto player = std::string(16, '\0');
    player.append("\1p\x82\x01\0"sv);
    player.append(36, '\0');
    const auto item = "\1\0\2\0\4\1\x0e\0\x0a"sv;
    const auto oldItem = "\2\2\0\4\1\x0e\0\x0a"sv;
    const auto itemData = std::string(10, '\0');
    const auto propertiesAndAbilities = std::string(16, '\0');
    const auto device = "\x03" "abc\x07\0\0\0"sv;
    const auto appended = [&](std::string_view heldItem, std::string_view passenger) {
        std::string body(player);
        body.append(heldItem);
        body.append(itemData);
        body.append(propertiesAndAbilities);
        body.append(passenger);
        body.append(device);
        return body;
    };
    const auto nativePlayer = appended(item, "\0"sv);
    check(12, nativePlayer, Status::Converted, appended(oldItem, {}));
    const auto seat = std::string("\1", 1) + std::string(23, '\0');
    for (char pose : {0, 1, 2})
        check(12, appended(item, seat + pose), Status::Converted, appended(oldItem, {}));
    check(12, appended(item, seat + '\3'), Status::Rejected);
    check(12, appended(item, seat), Status::Rejected);
    check(12, nativePlayer + '\0', Status::Rejected);

    const auto armorItem = "\1\0\1\0\0\1\x0e\0\0"sv;
    const auto oldArmorItem = "\1\0\1\0\0\1\0\x0e\0\0"sv;
    const auto armor = std::string("\x81\x01", 2) + std::string(armorItem) + std::string(32, '\0');
    const auto projectedArmor = std::string("\x81\x01", 2) + std::string(oldArmorItem) + std::string(32, '\0');
    check(32, armor, Status::Converted, projectedArmor);
    {
        using Inventory = P2225InventoryConversionStatus;
        std::string unmappable(item.substr(0, 7));
        wire::appendVarUInt32(unmappable, 0x002ddf5eU);
        unmappable.push_back('\12');
        check(12, appended(unmappable, "\0"sv), Status::Converted,
              player + '\0' + propertiesAndAbilities + std::string(device));
        const auto held = '\5' + unmappable + itemData + std::string("\3\3\0", 3);
        std::string output;
        requireP1001Egress(convertP2225MobEquipmentToP1001(held, output, 42) == Inventory::Converted &&
            output == '\5' + std::string(8, '\0') + std::string("\3\3\0", 3) &&
            convertP2225MobEquipmentToP1001(held, output, 5) == Inventory::Unsupported &&
            convertP2225MobEquipmentToP1001(held + 'x', output, 42) == Inventory::Malformed,
            "1001 held block fallback must be remote and fully framed");
        const auto mixed = '\5' + unmappable + itemData + std::string(armorItem) + std::string(24, '\0');
        requireP1001Egress(PrepareP1001Notification(32, mixed, output, nullptr, nullptr, 42) == Status::Converted &&
            output == '\5' + std::string(8, '\0') + std::string(oldArmorItem) + std::string(24, '\0') &&
            PrepareP1001Notification(32, mixed, output, nullptr, nullptr, 5) == Status::Omitted,
            "1001 unknown block slot must not suppress the rest of remote armor");
    }
    check(32, std::string_view(armor).substr(0, armor.size() - 8), Status::Rejected);

    check(46, "\5\x0b\0\0\0\x0e"sv, Status::Preserved);
    check(46, "\5\x26\0\0\0\x0e"sv, Status::Omitted);
    check(47, "\5\x0b\1"sv, Status::Preserved);
    check(47, "\5\x0b\2"sv, Status::Rejected);
    check(27, "\x03\x45\x02\0"sv, Status::Preserved);
    check(27, "\x03\x57\0\0"sv, Status::Omitted);
    check(27, "\x03\x45\x02\1"sv, Status::Rejected);
    check(56, "\0\0\0\x0a\0\0"sv, Status::Preserved);
    check(56, "\0\0\0\x0a\0"sv, Status::Rejected);
    check(74, "\x02\0\0\0\0\0\0\0\1\2"sv, Status::Converted, "\x02\0\0\0\0\0\0\0\0\1\2"sv);
    check(74, "\x02\1\0\0\0\0\0\0\1\2"sv, Status::Omitted);
    check(76, std::string(8, '\0'), Status::Converted, std::string(8, '\0'));
    check(82, std::string(20, '\0'), Status::Preserved);
    check(83, std::string(15, '\0'), Status::Rejected);
    check(83, std::string(14, '\0'), Status::Preserved);
    check(85, "\x01x\xbc\x4a\1\0"sv, Status::Converted, "\x01x\xbc\x4a\1"sv);
    check(85, "\x01x\xbc\x4a\1\1"sv, Status::Rejected);
    check(123, std::string("\x06splash"sv) + std::string(25, '\0'), Status::Preserved);
    check(123, std::string("\x05mount"sv) + std::string(25, '\0'), Status::Omitted);
    {
        const auto sound = [](std::string_view name, std::string_view extra) {
            std::string body(1, static_cast<char>(name.size()));
            body.append(name).append(12, '\0').append(extra);
            body.append("\3abc\1\0\1\2\3\4\5\6\7\10\1"sv).append(12, '\0');
            return body;
        };
        constexpr auto stone = "\xbd\xc7\xf7\xfc\x0f"sv; // Signed VarInt for 0x80310e21.
        for (auto name : {"item.use.on", "hit", "step", "break", "place"}) {
            const auto shared = sound(name, stone);
            check(123, shared, Status::Converted, shared);
            check(123, sound(name, "\xb8\xd1\xd9\x08"sv), Status::Converted,
                  sound(name, "\xe5\xc7\xc8\xca\x0b"sv)); // 0x008b345c -> 0xa356ee0d
            check(123, sound(name, "\0"sv), Status::Preserved);
            check(123, sound(name, "\1"sv), Status::Preserved);
            check(123, sound(name, "\2"sv), Status::Omitted);
            check(123, sound(name, "\xbc\xfd\xee\2"sv), Status::Omitted); // Terrain-only 0x002ddf5e.
        }
        check(123, sound("splash", stone), Status::Preserved);
        check(123, sound("jump", stone), Status::Omitted);
        check(123, sound("step", stone) + '\0', Status::Rejected);
    }
    check(177, "\x03test\0"sv, Status::Rejected);
    check(177, "\x04test\x03" "a\0b"sv, Status::Preserved);
    check(190, "\x01\x04test\x03" "a\0b"sv, Status::Preserved);
    check(190, "\x02\x04test\x03" "a\0b"sv, Status::Rejected);
    check(300, std::string(9, '\0'), Status::Preserved);
    check(300, std::string(8, '\0'), Status::Omitted);
    check(338, "\0"sv, Status::Preserved);
    check(338, "\1\3x:y\0\0\0\0\6linear\0\0\0"sv, Status::Preserved);
    check(338, "\1"sv, Status::Omitted);
    check(338, "\0\0"sv, Status::Rejected);

    auto dimension = std::string("\1\1x\x7f\x80\6\x02\0"sv) + std::string(19, '\0');
    check(180, dimension, Status::Converted, "\1\1x\x80\5\x7f\x02\0"sv);
    dimension[8] = '\x01';
    check(180, dimension, Status::Omitted);
    dimension.pop_back();
    check(180, dimension, Status::Rejected);
}

} // namespace magicstar::tests
