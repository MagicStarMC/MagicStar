#include "MagicStar/PacketAdapters/P944/P944Inventory.h"

#include <initializer_list>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {
using namespace packet_adapters;
using namespace std::string_literals;
using Status = P944InventoryStatus;
const std::string kAir(8, '\0');

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string descriptor(std::string_view name) {
    return "\x02\x03" "Aux\xff\x7f\x08\x04Name"s + static_cast<char>(name.size()) + std::string(name) + '\0';
}

std::string equipSlot(int slot, std::string_view name, std::span<const std::string_view> accepted) {
    auto bytes = "\x03\x0aslotNumber"s + static_cast<char>(slot * 2) + "\x0a\x04item"s + descriptor(name);
    bytes += "\x09\x0d" "acceptedItems\x0a"s + static_cast<char>(accepted.size() * 2);
    for (auto item : accepted) bytes += "\x0a\x08slotItem"s + descriptor(item) + '\0';
    return bytes + '\0';
}

std::string updateEquip(std::uint8_t id, std::initializer_list<std::string> slots) {
    auto body = static_cast<char>(id) + "\x0c\0\xf9\xff\xff\xff\x1f\x0a\0\x09\x05slots\x0a"s;
    body.push_back(static_cast<char>(slots.size() * 2));
    for (const auto& slot : slots) body += slot;
    return body + '\0';
}

void checkLayouts() {
    const auto saddle = equipSlot(0, "minecraft:saddle", detail::kP2225Saddle);
    const auto carpet = equipSlot(1, "minecraft:carpet", detail::kP2225Carpet);
    const auto horse = equipSlot(1, "minecraft:horsearmoriron", detail::kP2225HorseArmor);
    const auto oldHorse = equipSlot(1, "minecraft:horsearmoriron", detail::kP819HorseArmor);
    const auto oldWindow = updateEquip(1, {saddle, oldHorse});
    using Layout = detail::P2225MountEquipLayout;
    require(detail::ReadP2225MountEquipLayout(oldWindow, detail::kP819HorseArmor) == Layout::HorseArmor &&
            detail::ReadP2225MountEquipLayout(oldWindow) == Layout::Invalid &&
            detail::ReadP2225MountEquipLayout(updateEquip(1, {saddle, horse}), detail::kP819HorseArmor) == Layout::Invalid,
            "the four horse armor descriptors are specific to the 819 host");
    const auto nautilus = equipSlot(1, "minecraft:nautilusarmor", detail::kP2225NautilusArmor);
    auto mount = P944MountWindow::Read(updateEquip(1, {saddle}));
    require(mount.id() == 1 && mount.matches(1, 0) && !mount.matches(1, 1) && !mount.matches(2, 0),
            "saddle-only equipment escaped its slot or window");
    mount = P944MountWindow::Read(updateEquip(1, {carpet}));
    require(!mount.matches(1, 0) && mount.matches(1, 1), "reused carpet window retained a saddle slot");
    for (const auto& armor : {horse, nautilus}) {
        mount = P944MountWindow::Read(updateEquip(100, {saddle, armor}));
        require(mount.id() == 100 && mount.matches(100, 0) && mount.matches(100, 1) &&
                !mount.matches(100, 2) && !mount.matches(100, 0xffffffffU) && !mount.matches(1, 1),
                "two-slot mount accepted storage, a wrapped slot or a stale window");
    }
    const auto reject = [](std::string_view body) {
        require(P944MountWindow::Read(body).id() == 0, "invalid UpdateEquip opened a window");
    };
    for (auto id : {0, 101, 119, 120, 255}) reject(updateEquip(static_cast<std::uint8_t>(id), {saddle}));
    reject(updateEquip(5, {}));
    reject(updateEquip(5, {horse}));
    reject(updateEquip(5, {equipSlot(0, "minecraft:carpet", detail::kP2225Carpet)}));
    auto body = updateEquip(5, {saddle, horse});
    for (std::size_t n = 0; n < body.size(); ++n) reject(std::string_view(body).substr(0, n));
    reject(body + '\0');
    body[1] = 0;
    reject(body);
}

void checkProtocol(int protocol, P944MountWindow mount) {
    const auto layout = protocol == 944 ? Legacy924Or944::P944 : Legacy924Or944::P924;
    const auto clear = "\x02\x01\0\0"s + kAir;
    std::string out;
    const auto convert = [&](std::string_view slot) {
        return ConvertP2225InventorySlotToP944(slot, out, nullptr, layout, protocol, P944InventoryWindow(mount));
    };
    const auto expected = "\x02\x01"s + std::string(protocol <= 686 ? 1 : protocol == 712 ? 2 : 4, '\0');
    require(convert(clear) == Status::Converted && out == expected, "mount delta changed its address or empty name");
    auto named = expected;
    if (protocol > 712) named[2] = '\x1b';
    require(convert("\x02\x01\x01\x1b\0\0"s + kAir) == Status::Converted && out == named,
            "an explicit equipment container was replaced");

    const auto unnamed = protocol <= 712 || protocol == 898 ? Status::Converted : Status::Unsupported;
    require(convert("\x02\0\0\0"s + kAir) == unnamed && convert("\x03\x01\0\0"s + kAir) == unnamed &&
            convert("\x02\x81\x02\0\0"s + kAir) == unnamed, "wrong slot or window gained a new fallback");
    const auto mountAir = "\x02\x01\0\x01"s + kAir + kAir;
    require(convert(mountAir) == Status::Converted && out == expected,
            "an explicit empty backing item changed a mount clear");
    if (protocol > 712) {
        auto nonEmpty = mountAir;
        nonEmpty[4] = nonEmpty[6] = 1;
        auto dirtyAir = mountAir;
        dirtyAir[6] = 1;
        require(convert(nonEmpty) == Status::Unsupported && convert(dirtyAir) != Status::Converted &&
                convert("\x02\0\0\x01"s + kAir + kAir) == Status::Unsupported &&
                convert("\x02\x81\x02\0\x01"s + kAir + kAir) == Status::Unsupported &&
                convert("\x03\x01\0\x01"s + kAir + kAir) == Status::Unsupported && out == expected,
                "a mount accepted invalid storage or an unrelated equipment slot");
    }
    require(convert("\x00\x01\0\0"s + kAir) == Status::Converted &&
            convert("\x78\0\0\0"s + kAir) == Status::Converted, "player or armor exception regressed");
    const auto offhand = "\x77\0\0\0"s + kAir;
    const auto emptyOffhand = "\x77\0"s + expected.substr(2);
    require(convert(offhand) == Status::Converted && out == emptyOffhand,
            "offhand clear changed window, slot or empty item");
    const auto explicitEmpty = "\x77\0\0\x01"s + kAir + kAir;
    require(convert(explicitEmpty) == Status::Converted && out == emptyOffhand,
            "an explicit empty storage item must not change an offhand clear");
    const auto emptyHotbar = "\0\6"s + expected.substr(2);
    require(convert("\0\6\0\1"s + kAir + kAir) == Status::Converted && out == emptyHotbar &&
            convert(offhand) == Status::Converted && out == emptyOffhand,
            "empty storage changed the hotbar clear or subsequent offhand clear");
    if (protocol > 712) {
        auto nonEmpty = explicitEmpty;
        nonEmpty[4] = nonEmpty[6] = 1;
        auto dirtyAir = explicitEmpty;
        dirtyAir[6] = 1;
        require(convert("\x77\x01\0\0"s + kAir) == Status::Unsupported &&
                convert("\x77\x80\x02\0\0"s + kAir) == Status::Unsupported &&
                convert("\x77\x01\0\x01"s + kAir + kAir) == Status::Unsupported &&
                convert(nonEmpty) == Status::Unsupported && convert(dirtyAir) != Status::Converted &&
                out == emptyOffhand, "offhand fallback accepted real storage, invalid air or a nonzero slot");
    }
    out = "unchanged";
    for (std::size_t n = 0; n < explicitEmpty.size(); ++n)
        require(convert(std::string_view(explicitEmpty).substr(0, n)) == Status::Malformed && out == "unchanged",
                "truncated explicit storage changed output");
    for (std::size_t n = 0; n < clear.size(); ++n)
        require(convert(std::string_view(clear).substr(0, n)) == Status::Malformed &&
                convert(std::string_view(offhand).substr(0, n)) == Status::Malformed && out == "unchanged",
                "truncated equipment slot changed output");
    require(convert(clear + '\0') == Status::Malformed && convert("\x02\x01\0\x02"s + kAir) == Status::Malformed &&
            convert("\x02\x01\x02\0"s + kAir) == Status::Malformed && out == "unchanged",
            "invalid flags or trailing bytes reached an equipment slot");
    auto unbound = clear;
    unbound[4] = unbound[6] = 1;
    require(convert(unbound) == Status::Unsupported && out == "unchanged", "equipment bypassed item binding");
    mount = {};
    if (protocol > 712) {
        require(convert(mountAir) == Status::Unsupported && out == "unchanged",
                "empty storage reused a closed mount slot");
        mount = P944MountWindow::Read(updateEquip(2, {equipSlot(0, "minecraft:saddle", detail::kP2225Saddle)}));
        require(mount.id() == 2 && convert(mountAir) == Status::Unsupported && out == "unchanged",
                "a reused window retained an old equipment slot");
        mount = {};
    }
    require(convert(clear) == unnamed && (unnamed == Status::Converted || out == "unchanged"),
            "closed equipment window still authorized a delta");
}

void checkChests(int protocol) {
    if (protocol <= 712) return;
    const auto layout = protocol == 944 ? Legacy924Or944::P944 : Legacy924Or944::P924;
    const auto open = "\3\0\0\0\0\1"s;
    for (std::size_t n = 0; n < open.size(); ++n)
        require(!P944InventoryWindow::Open(std::string_view(open).substr(0, n)).id(),
                "truncated ContainerOpen created storage");
    for (const auto& invalid : {open + 'x', "\0\0\0\0\0\1"s, "\x77\0\0\0\0\1"s, "\3\1\0\0\0\1"s})
        require(!P944InventoryWindow::Open(invalid).id(), "non-storage window accepted");

    auto window = P944InventoryWindow::Open(open);
    std::string out;
    const auto publish = [&](const std::string& body) {
        return ConvertP2225InventoryContentToP944(body, out, nullptr, layout, protocol, &window);
    };
    const auto convert = [&](const std::string& body) {
        return ConvertP2225InventorySlotToP944(body, out, nullptr, layout, protocol, window);
    };
    const auto contents = [](int count) {
        return "\3"s + static_cast<char>(count) + std::string(8 * count, '\0') + "\7\0"s + kAir;
    };
    const auto clear = "\3\0\0\0"s + kAir;
    const auto expected = "\3\0\7\0\0\0"s;
    require(!window.hasChest(3) && publish(contents(27) + 'x') == Status::Malformed && !window.hasChest(3),
            "opening a window or rejecting a malformed snapshot enabled a slot");
    for (int count : {27, 54}) {
        require(publish(contents(count)) == Status::Converted && window.matchesChest(3, count - 1) &&
                    !window.matchesChest(3, count) && !window.matchesChest(4, 0),
                "chest name must be tied to a matching window and slot count");
        require(convert(clear) == Status::Converted && out == expected &&
                    convert("\3\0\0\1"s + kAir + kAir) == Status::Converted && out == expected,
                "nameless chest clear did not use the snapshot's LevelEntity name");
        require(convert("\3\0\1\6\0\0"s + kAir) == Status::Converted && out == "\3\0\6\0\0\0"s,
                "explicit container name was overwritten");
        auto last = clear;
        last[1] = static_cast<char>(count - 1);
        require(convert(last) == Status::Converted && out[1] == count - 1 && out[2] == 7,
                "last chest slot omitted");
        last[1] = static_cast<char>(count);
        out = "unchanged";
        require(convert(last) == Status::Unsupported && convert(clear + 'x') == Status::Malformed &&
                    convert("\3\0\0\1\0\0\1\0\0\0\0\0"s + kAir) != Status::Converted &&
                    out == "unchanged", "invalid chest delta was published");
    }
    auto different = contents(27);
    different[0] = 4;
    require(publish(different) == Status::Converted && window.matchesChest(3, 53),
            "another window replaced this chest's snapshot");
    auto dynamic = contents(27);
    dynamic.replace(dynamic.size() - 9, 1, "\1\1\0\0\0"s);
    require(publish(dynamic) == Status::Converted && !window.hasChest(3),
            "dynamic container reused a chest name");
    require(publish(contents(27)) == Status::Converted && publish(contents(9)) == Status::Converted &&
                !window.hasChest(3), "a non-chest snapshot retained old slots");
    require(publish(contents(27)) == Status::Converted && window.hasChest(3), "unable to reopen chest");
    window = P944InventoryWindow::Open(open);
    require(!window.hasChest(3) &&
                convert(clear) == (protocol == 898 ? Status::Converted : Status::Unsupported) &&
                (protocol != 898 || out[2] == 0), "a reused window inherited an old chest name");
}
} // namespace

void runP944MountWindowTests() {
    checkLayouts();
    const auto mount = P944MountWindow::Read(
        updateEquip(2, {equipSlot(1, "minecraft:carpet", detail::kP2225Carpet)}));
    for (int protocol : kP121SupportedProtocols) { checkProtocol(protocol, mount); checkChests(protocol); }
    for (int protocol : {924, 944}) { checkProtocol(protocol, mount); checkChests(protocol); }
    std::string out = "unchanged";
    require(ConvertP2225InventorySlotToP944("\x02\x01\0\0"s + kAir, out, nullptr, Legacy924Or944::P944,
                975, P944InventoryWindow(mount)) == Status::Unsupported && out == "unchanged",
            "mount exception leaked into another lane");
    require(ConvertP2225InventorySlotToP944("\x77\0\0\0"s + kAir, out, nullptr, Legacy924Or944::P944,
                975) == Status::Unsupported && out == "unchanged", "offhand exception leaked into another lane");
}
} // namespace magicstar::tests
