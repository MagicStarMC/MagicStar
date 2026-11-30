#include "MagicStar/PacketAdapters/P944/P944Actor.h"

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
    checkProjection([](std::string_view source, std::string& output) {
        return ConvertP2225ActorToP944(13, source, output, nullptr, 685);
    }, actorPrefix + nativeLinks + passengerOfBlock, actorPrefix + oldestLinks);
    checkProjection(ConvertP2225SetActorLinkToP121, kLink + kAngularVelocity, kLink);
}

void checkAttributes() {
    const auto prefix = "\x81\x01\x02"s;
    const auto health = "\0\0\0\0\0\0\xa0\x41\0\0\x60\x41"s;
    const auto healthEnd = "\0\0\xa0\x41\x10minecraft:health\x01\x02id\x04name"s + kWalk + "\x01\0\0\0\x02\0\0\0\x01"s;
    const auto hunger = "\0\0\0\0\0\0\xa0\x41\0\0\x80\x41"s;
    const auto hungerEnd = "\0\0\xa0\x41\x10minecraft:hunger\0"s;
    const auto bounds = "\0\0\x80\x3f\0\0\xc0\x41"s;
    const auto tick = "\x8f\x01"s;
    const auto body = prefix + health + bounds + healthEnd + hunger + bounds + hungerEnd + tick;
    checkProjection(ConvertP2225UpdateAttributesToP121, body, prefix + health + healthEnd + hunger + hungerEnd + tick);
    const auto empty = "\x81\x01\0"s + tick;
    checkProjection(ConvertP2225UpdateAttributesToP121, empty, empty);

    auto invalidModifier = body;
    invalidModifier[prefix.size() + health.size() + bounds.size() + healthEnd.size() - 1] = '\x02';
    std::string output = "sentinel";
    require(ConvertP2225UpdateAttributesToP121(invalidModifier, output) == Status::Malformed && output == "sentinel",
            "old attribute projection accepted a malformed modifier boolean");
}
} // namespace

void runP121ActorWave3Tests() {
    checkAbilities();
    checkSpawnEnvelopes();
    checkAttributes();
}
} // namespace magicstar::tests
