#include "MagicStar/PacketAdapters/P944/P944Actor.h"
#include "MagicStar/PacketAdapters/P121/P685Notifications.h"

#include <stdexcept>

namespace magicstar::tests {
namespace {
using namespace packet_adapters;
using namespace std::string_literals;
using Status = P2225ActorDataConversionStatus;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

const auto kFly = "\xcd\xcc\x4c\x3d"s;
const auto kVerticalFly = "\0\0\x80\x3f"s;
const auto kWalk = "\xcd\xcc\xcc\x3d"s;
const auto kAngularVelocity = "\0\0\x20\x41"s;
const auto kLink = "\x81\x01\x82\x01\x02\x01\0"s;
const auto kAbilityPrefix = "\x91\xff\xff\xff\xff\xff\xff\xff\x01\x02"s;
const auto kNativeBase = "\x01\0\x11\x60\x0c\0\x10\x20\x08\0"s + kFly + kVerticalFly + kWalk;
const auto kOldBase = "\x01\0\x11\x60\x04\0\x10\x20\0\0"s + kFly + kWalk;
const auto kNativeLoading = "\x05\0\x08\0\x08\0\x08\0\x08\0"s + kFly + kVerticalFly + kWalk;
const auto kOldLoading = "\x05\0\x08\0\0\0\x08\0\0\0"s + kFly + kWalk;
const auto kNativeAbilities = kAbilityPrefix + '\x02' + kNativeBase + kNativeLoading;
const auto kOldestAbilities = kAbilityPrefix + '\x01' + kOldBase;
const auto kOldAbilities = kAbilityPrefix + '\x02' + kOldBase + kOldLoading;

void checkProjection(auto convert, const std::string& source, const std::string& expected) {
    std::string output = "sentinel";
    require(convert(source, output) == Status::Converted && output == expected,
            "Wave 3 actor projection changed wire bytes");
    for (std::size_t size = 0; size < source.size(); ++size) {
        output = "sentinel";
        require(convert(std::string_view(source).substr(0, size), output) == Status::Malformed && output == "sentinel",
                "Wave 3 actor accepted a truncated body or altered output");
    }
    require(convert(source + '\0', output) == Status::Malformed && output == "sentinel",
            "Wave 3 actor accepted trailing bytes or altered output");
}

void checkAbilities() {
    for (const auto protocol : {685, 686, 712, 729, 748, 766, 776, 944}) {
        checkProjection([&](std::string_view source, std::string& output) {
            return ConvertP2225UpdateAbilitiesToP121(protocol, source, output);
        }, kNativeAbilities, protocol <= 686 ? kOldestAbilities : protocol < 776 ? kOldAbilities : kNativeAbilities);
    }
    auto unknownMask = kNativeAbilities;
    unknownMask[15] = '\x1c';
    std::string output = "sentinel";
    require(ConvertP2225UpdateAbilitiesToP121(766, unknownMask, output) == Status::Unsupported && output == "sentinel",
            "766 accepted an unverified ability mask");
    auto invalidVerticalFly = kNativeAbilities;
    invalidVerticalFly[27] = '\xc0';
    invalidVerticalFly[28] = '\x7f';
    require(ConvertP2225UpdateAbilitiesToP121(685, invalidVerticalFly, output) == Status::Malformed && output == "sentinel",
            "685 accepted a nonfinite source speed after dropping the vertical fly field");
}

void checkSpawnEnvelopes() {
    const auto playerPrefix = std::string(16, '\0') + "\x06player\x81\x01\0"s + std::string(36, '\0');
    const std::string nativePlayerTail(12, '\0'); // Empty instance, game mode, metadata, properties.
    const std::string legacyPlayerTail(5, '\0');
    const auto nativeLinks = '\x01' + kLink + kAngularVelocity;
    const auto oldestLinks = '\x01' + kLink;
    const auto passengerOfBlock = "\x01\x02\x04\x06"s + std::string(21, '\0');
    const auto deviceTail = "\x06" "device\x07\0\0\0"s;
    const auto player = playerPrefix + nativePlayerTail + kNativeAbilities + nativeLinks + passengerOfBlock + deviceTail;
    for (const auto protocol : {685, 686, 712, 766, 776, 944}) {
        checkProjection([&](std::string_view source, std::string& output) {
            return ConvertP2225ActorToP944(12, source, output, nullptr, protocol);
        }, player, playerPrefix + legacyPlayerTail
                     + (protocol <= 686 ? kOldestAbilities : protocol < 776 ? kOldAbilities : kNativeAbilities)
                     + (protocol <= 686 ? oldestLinks : nativeLinks) + deviceTail);
    }

    const auto actorPrefix = "\x02\x01\x10minecraft:zombie"s + std::string(44, '\0');
    const auto attributes = "\x01\x14minecraft:bounciness"s + std::string(12, '\0');
    const auto withPhysics = actorPrefix.substr(0, actorPrefix.size() - 4) + attributes + std::string(3, '\0');
    for (int protocol : {685, 712, 729, 748, 766, 776, 786, 800, 818, 819, 827, 844, 859, 860, 898}) {
        checkProjection([&](std::string_view source, std::string& output) {
            return ConvertP2225ActorToP944(13, source, output, nullptr, protocol);
        }, withPhysics + nativeLinks + passengerOfBlock,
           (protocol > 860 ? withPhysics : actorPrefix) + (protocol == 685 ? oldestLinks : nativeLinks));
    }
    checkProjection([](std::string_view source, std::string& output) {
        return ConvertP2225ActorToP944(13, source, output, nullptr, 685);
    }, actorPrefix + nativeLinks + passengerOfBlock, actorPrefix + oldestLinks);
    checkProjection(ConvertP2225SetActorLinkToP121, kLink + kAngularVelocity, kLink);
}

void checkMetadataLimits() {
    std::string flags, earlyFlags;
    // ZigZag shifts flags 118 and 119 in the second word to bits 55 and 56.
    binary::appendVarUInt(flags, std::uint64_t{3} << 55);
    binary::appendVarUInt(earlyFlags, std::uint64_t{1} << 55);
    const auto source = "\1\4\x5c\7\7"s + flags +
        "\x83\1\7\7\2\x84\1\4\4\1x\x85\1\6\6\2\4\6\0\0\5"s;
    const auto early = "\1\2\x5c\7"s + earlyFlags + "\x83\1\7\2\0\0\5"s;
    const auto later = "\1\4\x5c\7"s + flags +
        "\x83\1\7\2\x84\1\4\1x\x85\1\6\2\4\6\0\0\5"s;
    for (int protocol : {685, 686, 712, 729, 748, 766, 776}) {
        checkProjection([&](std::string_view body, std::string& output) {
            return ConvertP2225ActorToP944(39, body, output, nullptr, protocol);
        }, source, protocol < 776 ? early : later);
    }
}

void checkAttributes() {
    const auto prefix = "\x81\x01\x02"s;
    const auto health = "\0\0\0\0\0\0\xa0\x41\0\0\x60\x41"s;
    const auto healthEnd = "\0\0\xa0\x41\x10minecraft:health\x01\x02id\x04name"s + kWalk + "\x01\0\0\0\x02\0\0\0\x01"s;
    const auto hunger = "\0\0\0\0\0\0\xa0\x41\0\0\x80\x41"s;
    const auto hungerEnd = "\0\0\xa0\x41\x17minecraft:player.hunger\0"s;
    const auto bounds = "\0\0\x80\x3f\0\0\xc0\x41"s;
    const auto tick = "\x8f\x01"s;
    const auto body = prefix + health + bounds + healthEnd + hunger + bounds + hungerEnd + tick;
    const auto empty = "\x81\x01\0"s + tick;
    std::string physics;
    for (std::string_view name : {"minecraft:air_drag_modifier", "minecraft:friction_modifier", "minecraft:bounciness"}) {
        physics += health + bounds + kWalk + static_cast<char>(name.size());
        physics.append(name).push_back('\0');
    }
    for (int protocol : {685, 686, 712, 729, 748, 766, 776, 786, 800, 818, 819, 827, 844, 859, 860}) {
        const auto convert = [protocol](std::string_view bytes, std::string& out) {
            return ConvertP2225UpdateAttributesToP121(protocol, bytes, out);
        };
        const auto expected = protocol < 729 ? prefix + health + healthEnd + hunger + hungerEnd + tick : body;
        checkProjection(convert, body, expected);
        checkProjection(convert, empty, empty);
        checkProjection(convert, "\x81\x01\x05"s + health + bounds + healthEnd + physics + hunger + bounds + hungerEnd + tick,
                        expected);
        checkProjection(convert, "\x81\x01\x03"s + physics + tick, empty);
        const auto resistance = [&tick](std::string minimum, std::string value, int layout) {
            const auto bounds = minimum + kVerticalFly;
            return "\1\1"s + bounds + value + (layout >= 729 ? bounds : ""s) +
                   std::string(4, '\0') + "\x1eminecraft:knockback_resistance\0"s + tick;
        };
        const auto negative = "\0\0\0\xc0"s;
        checkProjection(convert, resistance(negative, kWalk, 2225), resistance(std::string(4, '\0'), kWalk, protocol));
        checkProjection(convert, resistance(negative, negative, 2225), resistance(negative, negative, protocol));
    }

    auto invalidModifier = body;
    invalidModifier[prefix.size() + health.size() + bounds.size() + healthEnd.size() - 1] = '\x02';
    std::string output = "sentinel";
    require(ConvertP2225UpdateAttributesToP121(712, invalidModifier, output) == Status::Malformed && output == "sentinel",
            "old attribute projection accepted a malformed modifier boolean");
}

void checkP685Notifications() {
    const auto zeros = [](int count) { return std::string(count, '\0'); };
    const auto nbt = "\x0a\0\0"s;
    const auto check = [](unsigned id, const std::string& body, const std::string& expected) {
        std::string out = "untouched";
        if (ProjectP685Notification(id, body, out) != true || out != expected)
            throw std::runtime_error("685 wrong notification " + std::to_string(id));
        for (std::size_t i = 0; i < body.size(); ++i)
            if (ProjectP685Notification(id, std::string_view(body).substr(0, i), out) != false || out != expected)
                throw std::runtime_error("685 truncated notification " + std::to_string(id));
        require(ProjectP685Notification(id, body + '\0', out) == false && out == expected,
                "685 notification accepted trailing data");
    };
    const auto same = [&](unsigned id, const std::string& body) { check(id, body, body); };
    same(16, zeros(12));
    same(54, "\1x\0\10\0\0\0"s);
    same(55, zeros(13));
    check(65, "\2\0\1\0\x47"s, "\2\0\1\x8e\1"s);
    check(65, "\2\2\1\1\2\3\4\5\6"s, "\2\2\1\2\6\4\5\6"s);
    check(65, "\2\12\0\5\7\xff\xff\2\0"s, "\2\12\0\1\16\4"s);
    check(65, "\2\12\0\5\x80\1\3\0\1\0"s, "\2\12\0\6\x80\2\2"s);
    check(65, "\2\12\0\5\xff\xff\xff\xff\x0f\2\0\3\0"s, "\2\12\0\4\1\6"s);
    check(65, "\2\22\0\25"s, "\2\22\0"s);
    const auto address = "\4host\xbc\x4a"s;
    for (int protocol : {685, 686, 712, 729}) {
        for (char reload : {'\0', '\1'}) {
            const auto body = address + reload + '\0';
            const auto expected = protocol == 729 ? address + reload : address;
            std::string converted;
            require(ConvertEarlyP121Transfer(protocol, body, converted) && converted == expected,
                    "wrong early 1.21 transfer reload layout");
            for (std::size_t n = 0; n < body.size(); ++n)
                require(!ConvertEarlyP121Transfer(protocol, body.substr(0, n), converted) && converted == expected,
                        "accepted truncated transfer");
            for (const auto& bad : {address + "\0\1"s, address + "\2\0"s, body + '\0', "\1x\0\0\0\0"s})
                require(!ConvertEarlyP121Transfer(protocol, bad, converted) && converted == expected,
                        "invalid transfer changed destination");
        }
    }
    same(89, "\2{}"s);
    check(91, "\7\6\5\4\3\2\1\0\x0f\x0e\x0d\x0c\x0b\x0a\x09\x08\2"s,
              "$00010203-0405-0607-0809-0a0b0c0d0e0f\2"s);
    same(95, "\3uri"s);
    same(99, "\1a\2xy\0\1\2"s + zeros(9));
    same(109, "\2\1\2\3\4"s);
    same(133, "\1x\1"s + nbt + '\2');
    same(133, "\1x\0\1"s);
    same(134, nbt);
    same(137, zeros(10));
    check(137, zeros(6) + "\1\1\0\1\1x\0\1\1a\1b"s, zeros(6) + "\1\0\1\1x\0\1\1a\1b"s);
    same(150, "\1x\1"s);
    same(153, "\2\1"s + nbt);
    same(155, "\2\1x"s);
    const auto bounds = "\1"s + nbt + "\1x\1y"s;
    check(166, bounds + "\1\1\2\3\6\4\0\1v"s, bounds + "\1\xff\xff\xff\xff\x0f\2\3\3\4\0\1v"s);
    same(167, "\x81\1\2"s);
    same(168, "\1"s);
    same(169, zeros(8) + "\2\1x\0\0\0"s);
    same(170, "\1a\1b"s);
    same(177, "\1x\2\0y"s);
    same(181, "\1a\1\0\0\0\2{}"s);
    same(183, "\4\1\1x"s);
    same(192, kFly + kWalk);
    check(197, kNativeAbilities, kOldestAbilities);
    same(195, "\1\0\1x"s);
    same(304, "\1\x81\1"s);
    same(309, "\7\0\0\0"s);
    struct Binding {
        int protocol() const { return 685; }
        std::optional<int> TargetId(int id) const {
            if (id == 883) return 285;
            return std::nullopt;
        }
    } binding;
    std::string event;
    require(detail::ConvertP685Event("\2\76\1\24\x73\3"s + zeros(12), &binding, event) &&
            event == "\2\76\1\x1d\1"s + zeros(12) &&
            detail::ConvertP685Event("\2\42\1\14\x73\3"s, &binding, event) && event == "\2\42\1\xba\4"s,
            "685 event item binding or fixed-width encoding");
    std::string out = "sentinel";
    require(!ProjectP685Notification(144, {}, out).has_value() &&
            ProjectP685Notification(65, "\2\0\1\1\x47"s, out) == false &&
            ProjectP685Notification(65, "\2\76\1\24"s + zeros(14), out) == false &&
            !ConvertEarlyP121Transfer(748, address + "\1\0"s, out) &&
            ProjectP685Notification(169, zeros(8) + "\1"s + zeros(4), out) == false &&
            ProjectP685Notification(192, "\0\0\x80\x7f"s + kFly, out) == false && out == "sentinel",
            "685 unsupported notification or invalid field escaped");
}

} // namespace

void runP121ActorWave3Tests() {
    checkP685Notifications();
    checkAbilities();
    checkSpawnEnvelopes();
    checkMetadataLimits();
    checkAttributes();
}
} // namespace magicstar::tests
