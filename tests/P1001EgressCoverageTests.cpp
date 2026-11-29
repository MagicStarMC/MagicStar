#include "MagicStar/PacketAdapters/P1001/P1001ServerNotifications.h"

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
    const auto check = [](std::uint32_t id, std::string_view source, Status expected,
                          std::string_view projected = "sentinel") {
        std::string output = "sentinel";
        requireP1001Egress(PrepareP1001Notification(id, source, output) == expected && output == projected,
                          "p1001 egress status and output must agree with the fixture");
    };

    for (const auto id : {16U, 324U, 351U, 353U, 355U, 357U, 359U})
        requireP1001Egress(ClassifyP1001Notification(id) == Route::Omit, "absent or disabled retail notification");
    for (const auto id : {76U, 82U, 83U, 180U, 338U})
        requireP1001Egress(ClassifyP1001Notification(id) == Route::Bootstrap, "bootstrap ordering");
    for (const auto id : {12U, 25U, 27U, 32U, 46U, 47U, 56U, 74U, 81U, 85U, 93U, 123U, 124U, 177U, 190U})
        requireP1001Egress(ClassifyP1001Notification(id) == Route::Play, "authenticated play route required");
    requireP1001Egress(ClassifyP1001Notification(352) == Route::Unrouted, "retain existing RecordStarted handling");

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
    check(12, appended(item, std::string("\1", 1) + std::string(24, '\0')), Status::Omitted);
    check(12, nativePlayer + '\0', Status::Rejected);

    const auto armorItem = "\1\0\1\0\0\1\x0e\0\0"sv;
    const auto oldArmorItem = "\1\0\1\0\0\1\0\x0e\0\0"sv;
    const auto armor = std::string("\x81\x01", 2) + std::string(armorItem) + std::string(32, '\0');
    const auto projectedArmor = std::string("\x81\x01", 2) + std::string(oldArmorItem) + std::string(32, '\0');
    check(32, armor, Status::Converted, projectedArmor);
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
    check(177, "\x03test\0"sv, Status::Rejected);
    check(177, "\x04test\x03" "a\0b"sv, Status::Preserved);
    check(190, "\x01\x04test\x03" "a\0b"sv, Status::Preserved);
    check(190, "\x02\x04test\x03" "a\0b"sv, Status::Rejected);
    check(338, "\0"sv, Status::Preserved);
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
