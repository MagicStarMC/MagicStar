#include "MagicStar/PacketAdapters/Common/LegacyOffhandFeedback.h"
#include "MagicStar/PacketAdapters/P1001/P1001ServerNotifications.h"
#include "MagicStar/PacketAdapters/P2168/P2168LevelEvent.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerAuthInput.h"
#include "MagicStar/PacketAdapters/P2168/P2168TransactionReply.h"
#include "MagicStar/PacketAdapters/P944/P944Gameplay.h"
#include "MagicStar/PacketAdapters/P944/P944Input.h"
#include "MagicStar/PacketAdapters/P944/P944Inventory.h"
#include "MagicStar/PacketAdapters/P975/P975LevelEvent.h"

#include <array>
#include <bit>
#include <initializer_list>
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

std::string bytes(std::initializer_list<unsigned> values) {
    std::string output;
    for (const auto value : values) output.push_back(static_cast<char>(value));
    return output;
}

struct InteractionSample {
    std::string early;
    std::string classic;
    std::string native;
};

InteractionSample clickAir(bool unsignedY, bool airHand) {
    const auto oldItem = airHand ? bytes({0}) : bytes({10, 1, 0, 0, 0, 0, 10}) + std::string(10, '\0');
    const auto nativeItem = airHand ? std::string(8, '\0')
        : bytes({0xf4, 1, 1, 0, 0, 0, 0, 10}) + std::string(10, '\0');
    const auto signedCoordinates = bytes({4, 0x80, 1, 6});
    const auto coordinates = unsignedY ? bytes({4, 64, 6}) : signedCoordinates;
    const auto slot = airHand ? 1U : 4U;
    const auto vectors = std::string(24, '\0');
    std::string claimedBlock;
    wire::appendVarUInt32(claimedBlock, 0xdbf44120U);
    const auto oldPrediction = unsignedY ? bytes({1}) : bytes({1, 1});
    return {
        bytes({1, 2}) + coordinates + bytes({12, slot}) + oldItem + vectors + claimedBlock + oldPrediction,
        bytes({2, 2}) + signedCoordinates + bytes({6, slot}) + nativeItem + vectors + claimedBlock + bytes({1, 1}),
        bytes({2, 2}) + signedCoordinates + bytes({255, slot, 0}) + nativeItem + vectors +
            bytes({0, 1, unsignedY ? 0U : 1U}),
    };
}

std::string legacyInputPrefix() {
    return bytes({0x90, 1}) + std::string(32, '\0') +
        bytes({0x80, 0x80, 0x80, 0x80, 0x40, 1, 0, 0}) + std::string(21, '\0');
}

std::string nativeInputPrefix() {
    return std::string(32, '\0') + bytes({1, 68, 1, 0, 0}) + std::string(21, '\0') + bytes({1});
}

void checkEarlyItemUse() {
    const P975ItemResolvers itemAccess{{}, [](std::int16_t id, std::uint32_t metadata, std::uint32_t)
        -> std::optional<P975NativeItem> {
        return id == 5 && metadata == 0 ? std::optional<P975NativeItem>{{500, 0}} : std::nullopt;
    }};
    unsigned worldReads = 0;
    const P975TransactionResolvers transaction{itemAccess, [&](const auto&) -> std::optional<std::uint32_t> {
        ++worldReads;
        return std::nullopt;
    }};
    const P975PlayerAuthInputResolvers input{transaction, {}};
    for (const auto protocol : {776, 786, 800, 818, 819, 827, 844, 859, 860, 898, 924, 944, 975}) {
        const auto project = SelectLegacyBlockProjector(protocol);
        const auto standalone = [&](std::string_view body, std::string& output) {
            if (protocol <= 924)
                return ConvertP944TransactionBodyToP2225<Legacy924Or944::P924>(body, output, transaction, project);
            if (protocol == 944) return ConvertP944TransactionBodyToP2225(body, output, transaction);
            return ConvertP975InventoryTransactionBodyToP2225(body, output, transaction);
        };
        const auto sample = clickAir(protocol <= 924, false);
        auto source = bytes({0, 2, 0}) + sample.early;
        const auto expected = bytes({0, 0, 2, 0}) + sample.native;
        std::string output;
        require(standalone(source, output) == P975InventoryStatus::Converted && output == expected && !worldReads,
                "early ClickAir must translate the held item and ignore world placeholders");
        source.replace(0, 1, bytes({5, 0}));
        require(standalone(source, output) == P975InventoryStatus::Converted &&
                    output == bytes({5}) + expected.substr(1),
                "standalone legacy requests can encode an empty list for odd request IDs");

        const auto frame = legacyInputPrefix() + bytes({5, 0}) + sample.early + std::string(28, '\0');
        const auto frameExpected = bytes({0x90, 1}) + nativeInputPrefix() + bytes({5, 0, 0}) +
            sample.native + std::string(32, '\0');
        const auto status = protocol <= 924 ?
                            ConvertP944PlayerAuthInputFrameToP2225<Legacy924Or944::P924>(frame, output, input, project)
                          : protocol == 944 ? ConvertP944PlayerAuthInputFrameToP2225(frame, output, input)
                                            : ConvertP975PlayerAuthInputFrameToP2225(frame, output, input);
        require(status == PlayerAuthInputConversionStatus::Converted && output == frameExpected && !worldReads,
                "embedded legacy item use omits the list for odd IDs, then translates ClickAir");

        const auto releaseSource = [](unsigned action) {
            return bytes({0, 4, 0, action, 4, 10, 1, 0, 0, 0, 0, 10}) + std::string(22, '\0');
        };
        for (const auto action : {0U, 1U}) {
            require(standalone(releaseSource(action), output) == P975InventoryStatus::Converted &&
                        output == bytes({0, 0, 4, 0, action * 2, 4, 0xf4, 1, 1, 0, 0, 0, 0, 10}) +
                                  std::string(23, '\0') && !worldReads,
                    "legacy Release/Consume preserves action and maps the held stack");
        }
    }
    const auto sample = clickAir(false, false);
    for (const auto action : {0, 2}) {
        auto source = bytes({0, 2, 0}) + sample.early;
        source[3] = static_cast<char>(action);
        source[9] = '\x0a';
        std::string output = "unchanged";
        require(ConvertP975InventoryTransactionBodyToP2225(source, output, transaction) ==
                    P975InventoryStatus::Unsupported && output == "unchanged",
                "ClickBlock and Destroy still check the real world claim");
    }
    require(worldReads == 2, "only real block interactions may consult the loaded world");
}

void checkLegacyWorldUse() {
    using Inventory = P975InventoryStatus;
    using Input = PlayerAuthInputConversionStatus;
    constexpr std::uint32_t residual = 0x03eb9effU;
    constexpr std::uint32_t stone = 0x80310e21U;
    constexpr std::uint32_t air = 0xdbf44120U;
    const auto vectors = std::string(24, '\0');
    // Item 5 claims the signed ZigZag stone ID, but its native block only has a display alias.
    const auto heldStone = bytes({10, 1, 0, 0, 0, 0xbd, 0xc7, 0xf7, 0xfc, 0x0f, 10}) + std::string(10, '\0');
    for (const int protocol : {944, 924, 898, 860, 859, 844, 827, 819, 818, 800, 786, 776, 766, 748, 729, 712, 686, 685}) {
        const auto project = SelectLegacyBlockProjector(protocol);
        const auto action = protocol <= 686 ? bytes({0}) : bytes({0, 0});
        const auto prediction = protocol == 944 ? bytes({0, 0}) : protocol <= 686 ? bytes({}) : bytes({0});
        // Standalone and packed uses both click (2, 64, 3).
        const auto signedPos = bytes({4, 0x80, 1, 6});
        const auto unsignedPos = bytes({4, 64, 6});
        const auto& position = protocol == 944 ? signedPos : unsignedPos;
        const auto standalone = bytes({0, 2, 0}) + action + position;
        // Sneaking (8), PerformItemInteraction (34) and, when available, SneakCurrentRaw (64).
        const auto flags = protocol >= 766 ? bytes({0x80, 0x82, 0x80, 0x80, 0xc0, 0x80, 0x80, 0x80, 0x80, 2})
                                           : bytes({0x80, 0x82, 0x80, 0x80, 0x40});
        const auto nativeFlags = protocol >= 766 ? bytes({3, 16, 68, 0x80, 1}) : bytes({2, 16, 68});
        const auto prefix = bytes({0x90, 1}) + std::string(32, '\0');
        const auto embedded = prefix + flags + bytes({1, 0, 0}) + std::string(protocol >= 748 ? 21 : 13, '\0') +
            bytes({0, 0}) + action + position;
        const auto tail = std::string(protocol >= 766 ? 28 : protocol == 748 ? 20 : 8, '\0');
        // At zero pitch and yaw the synthesized direction is (-0, -0, 1).
        const auto nativeTail = protocol < 748
            ? std::string(12, '\0') + bytes({0, 0, 0, 128, 0, 0, 0, 128, 0, 0, 128, 63}) + std::string(8, '\0')
            : std::string(32, '\0');
        const auto check = [&](std::optional<std::uint32_t> loaded, std::uint32_t claim, Inventory expected,
                               std::string held = bytes({0}), std::string nativeHeld = std::string(8, '\0')) {
            P975PlayerAuthInputResolvers resolve;
            resolve.transaction.block = [&](const auto& position) {
                require(position == std::array<std::int32_t, 3>{2, 64, 3}, "world lookup used the wrong position");
                return loaded;
            };
            resolve.transaction.item.native_item = [](std::int16_t id, std::uint32_t, std::uint32_t) {
                if (id == 387) return P975NativeItem{358, 0};
                return P975NativeItem{500, residual};
            };
            auto use = bytes({10, 4}) + held + vectors;
            wire::appendVarUInt32(use, claim);
            use += prediction;
            auto native = bytes({0, 0}) + signedPos + bytes({5, 4, 0}) + nativeHeld + vectors;
            wire::appendVarUInt32(native, loaded.value_or(0));
            native += bytes({0, 0});
            const auto body = standalone + use;
            std::string output = "unchanged";
            const auto status = protocol == 944 ? ConvertP944TransactionBodyToP2225(body, output, resolve.transaction)
                : protocol == 924 ? ConvertP944TransactionBodyToP2225<Legacy924Or944::P924>(body, output, resolve.transaction)
                : ConvertP121TransactionBodyToP2225(protocol, body, output, resolve.transaction, project);
            require(status == expected && output == (expected == Inventory::Converted
                        ? bytes({0, 0, 2, 0}) + native : "unchanged"),
                    "#30 must verify the displayed terrain and forward only the loaded block");
            const auto frame = embedded + use + tail;
            output = "unchanged";
            const auto input = protocol == 944 ? ConvertP944PlayerAuthInputFrameToP2225(frame, output, resolve)
                : protocol == 924 ? ConvertP944PlayerAuthInputFrameToP2225<Legacy924Or944::P924>(frame, output, resolve)
                : ConvertP121PlayerAuthInputFrameToP2225(protocol, frame, output, resolve, project);
            if (expected == Inventory::Converted) {
                require(input == Input::Converted && output == prefix + nativeFlags + bytes({1, 0, 0}) +
                            std::string(21, '\0') + bytes({1, 0, 0, 0}) + native + nativeTail,
                        "#144 must preserve sneak flags and the loaded block in the same input frame");
            } else {
                require(input == Input::Unsupported && output == "unchanged",
                        "#144 published input with an unverified block claim or held item");
            }
        };
        const auto displayedResidual = protocol <= 766 ? 0x754f00b8U : stone;
        check(residual, displayedResidual, Inventory::Converted);
        if (protocol <= 766) check(residual, stone, Inventory::Unsupported);
        check(stone, stone, Inventory::Converted);
        check(std::nullopt, stone, Inventory::Unsupported);
        check(0, stone, Inventory::Unsupported);
        check(residual, residual, Inventory::Unsupported);
        check(residual, displayedResidual, Inventory::Unsupported, heldStone);
        if (protocol == 944) {
            const auto shield = bytes({1, 0, 0, 0, 0, 18}) + std::string(10, '\0') +
                                bytes({0x34, 0x12, 0, 0, 0, 0, 1, 0});
            check(residual, stone, Inventory::Converted, bytes({0x86, 6}) + shield, bytes({0x66, 1}) + shield);
        }
        if (protocol < 944) check(detail::kBlockIntroducedIn944, air, Inventory::Unsupported);
        // This state is exact from 844 onward, but absent from the earlier palettes.
        check(0x00135230U, protocol <= 766 ? 0x87d0c859U : stone,
              protocol <= 827 ? Inventory::Converted : Inventory::Unsupported);
        if (protocol <= 766) check(0x00135230U, stone, Inventory::Unsupported);
        if (protocol >= 712 && protocol <= 766) {
            check(650702320U, 2087247240U, Inventory::Converted);
            check(650702320U, stone, Inventory::Unsupported);
        }
        check(0x00135230U, 0x00135230U, protocol <= 827 ? Inventory::Unsupported : Inventory::Converted);
    }
}

void checkTransactionReplyHeaders() {
    using Status = P944InventoryStatus;
    const auto mismatch = bytes({1, 0});
    for (const auto target : {Legacy924Or944::P924, Legacy924Or944::P944}) {
        std::string output;
        const auto check = [&](std::string native, std::string legacy) {
            require(ConvertP2225InventoryTransactionToP944(native + mismatch, output, nullptr, target) ==
                        Status::Converted && output == legacy + mismatch,
                    "standalone transaction reply misplaced the legacy slots list");
        };
        check(bytes({0, 0}), bytes({0}));
        check(bytes({1, 0}), bytes({1, 0})); // -1
        check(bytes({5, 0}), bytes({5, 0})); // -3
        check(bytes({2, 0}), bytes({2, 0})); // +1
        check(bytes({3, 1, 0}), bytes({3, 0})); // -2, empty list
        check(bytes({3, 1, 1, 7, 2, 3, 6}), bytes({3, 1, 7, 2, 3, 6}));

        output = "unchanged";
        for (const auto& invalid : {bytes({3, 0}), bytes({5, 1, 0}), bytes({0, 1, 0}),
                                    bytes({3, 1, 1, 7, 90}) + std::string(90, '\0')})
            require(ConvertP2225InventoryTransactionToP944(invalid + mismatch, output, nullptr, target) ==
                        Status::Unsupported && output == "unchanged",
                    "a missing, spurious or oversized native slot list must be rejected");
    }
}

void checkUseItemReplies() {
    using Status = P944InventoryStatus;
    std::string stone;
    wire::appendVarUInt32(stone, 0x80310e21U);
    const auto vectors = std::string(24, '\0');
    // Request -3, ClickBlock at (2, -4, 3), face 5, hotbar slot 2, main hand.
    const auto native = bytes({5, 0, 2, 0, 0, 2, 4, 7, 6, 5, 4, 0}) + std::string(8, '\0') +
        vectors + stone + bytes({1, 1});
    const auto unsignedPosition = bytes({4, 0xfc, 0xff, 0xff, 0xff, 0x0f, 6});
    const auto tail = bytes({10, 4, 0}) + vectors + stone;
    const auto early = bytes({5, 0, 2, 0, 0}) + unsignedPosition + tail;
    const auto predicted = bytes({5, 0, 2, 0, 0, 2}) + unsignedPosition + tail + bytes({1});
    const auto cooldown = bytes({5, 0, 2, 0, 0, 2, 4, 7, 6}) + tail + bytes({1, 1});
    for (int protocol : {685, 686, 712, 729, 748, 766, 776, 786, 800, 818, 819, 827, 844, 859, 860, 898, 924, 944}) {
        const auto target = protocol == 944 ? Legacy924Or944::P944 : Legacy924Or944::P924;
        std::string output;
        const auto convert = [&](std::string_view source) {
            return ConvertP2225InventoryTransactionToP944(source, output, nullptr, target, protocol);
        };
        const auto& expected = protocol <= 686 ? early : protocol <= 924 ? predicted : cooldown;
        require(convert(native) == Status::Converted && output == expected,
                "UseItem reply has the wrong trigger, Y, prediction or cooldown layout");
        const auto reject = [&](std::size_t offset, char value, Status status) {
            auto invalid = native;
            invalid[offset] = value;
            require(convert(invalid) == status && output == expected,
                    "UseItem reply accepted an invalid source field or changed output on failure");
        };
        reject(4, 8, Status::Unsupported); // Unknown action.
        reject(5, 3, Status::Unsupported); // Unknown trigger, even on clients without prediction.
        reject(9, 6, Status::Unsupported); // Invalid face.
        reject(10, 18, Status::Unsupported); // Outside the hotbar.
        reject(11, 1, Status::Unsupported); // Offhand.
        reject(native.size() - 2, 2, Status::Malformed);
        reject(native.size() - 1, 2, Status::Malformed);
        require(convert(std::string_view(native).substr(0, native.size() - 1)) == Status::Malformed &&
                    convert(native + '\0') == Status::Malformed && output == expected,
                "UseItem replies must validate the full native prediction tail");
    }
}

void checkOffhandFeedback() {
    const auto flags = bytes({0, 0, 2, 0, 2, 2, 4, 7, 6, 255, 12, 1});
    const auto shield = bytes({0x66, 1, 1, 0, 0, 1, 5, 0, 18}) + std::string(10, '\0') +
                        bytes({0x34, 0x12, 0, 0, 0, 0, 1, 0});
    const auto tail = std::string(25, '\0') + bytes({1, 1});
    const auto use = flags + shield + tail;
    unsigned resolved = 0;
    const auto lookup = [&](std::int16_t item, std::uint32_t aux) -> std::optional<ItemIdentity> {
        ++resolved;
        if (item != 358) return std::nullopt;
        if (aux == 1) return ItemIdentity{"minecraft:apple", 0};
        return ItemIdentity{"minecraft:shield", aux == 2 ? 1U : 0U};
    };
    const auto omit = [&](std::string_view body) {
        return OmitLegacyOffhandShieldFeedback(819, 129, body, lookup);
    };
    for (std::size_t size = 0; size < use.size(); ++size)
        require(!omit(std::string_view(use).substr(0, size)), "partial offhand use cannot be omitted");
    for (int protocol : {0, 687, 897, 2200, 2193, 2225, 2259})
        require(!OmitLegacyOffhandShieldFeedback(protocol, 129, use, lookup), "wrong offhand recipient");
    require(!OmitLegacyOffhandShieldFeedback(819, 0, use, lookup) && !omit(use + '\0'),
            "offhand omission requires a complete world notification");
    auto changed = use;
    changed[3] = 1;
    changed.insert(4, bytes({0, 1, 0, 0, 6}) + std::string(8, '\0') + shield);
    require(!omit(changed) && !omit(bytes({3, 1, 1, 7, 1, 6}) + use.substr(2)),
            "a real slot change or a legacy slot list must reach inventory handling");
    const auto rejectField = [&](std::size_t offset, char value) {
        auto invalid = use;
        invalid[offset] = value;
        require(!omit(invalid), "offhand omission accepted an unrelated or invalid field");
    };
    rejectField(0, 5);   // Pending request -3.
    rejectField(2, 3);   // UseItemOnActor.
    rejectField(4, 0);   // ClickBlock.
    rejectField(5, 3);   // Unknown trigger.
    rejectField(9, 5);   // Block face.
    rejectField(10, 18); // Slot 9.
    rejectField(11, 0);  // Main hand.
    rejectField(11, 2);
    rejectField(14, 2);  // Stack count.
    rejectField(17, 2);  // Invalid stack ID presence.
    rejectField(18, 0);
    rejectField(19, 1);  // Held block.
    rejectField(use.size() - 3, 1); // Target block.
    rejectField(use.size() - 2, 2);
    rejectField(use.size() - 1, 2);
    auto nonfinite = use;
    nonfinite.replace(flags.size() + shield.size(), 4, "\0\0\x80\x7f"sv);
    auto shortShield = shield.substr(0, shield.size() - 8);
    shortShield[8] = 10;
    require(!omit(nonfinite) && !omit(flags + shortShield + tail) && !resolved,
            "validate vectors and the minimum shield trailer before consulting the registry");
    rejectField(12, 0x67); // Missing item.
    rejectField(16, 1);    // Different item identity.
    rejectField(16, 2);    // Unexpected block identity.
    require(omit(use) && resolved == 4, "only the current registry can identify offhand shield feedback");
}

void checkEmptyHandReplies() {
    using Status = P2225InventoryConversionStatus;
    for (unsigned variant : {2U, 3U, 4U}) {
        const auto native = bytes({0, 0, variant, 0});
        const auto legacy = bytes({0, variant, 0});
        const auto classic = bytes({0, 0, 1, variant, 1, 0});
        const auto prefix = variant == 2 ? bytes({2, 0, 0, 0, 0, 255}) :
                            variant == 3 ? bytes({130, 1, 2}) : bytes({2});
        const auto vectors = std::string(variant == 4 ? 12 : 24, '\0');
        const auto air = std::string(8, '\0');
        const auto prediction = std::string(variant == 2 ? 3 : 0, '\0');
        const auto reply = [&](unsigned slot, unsigned hand, const std::string& item) {
            auto body = native + prefix + bytes({slot});
            if (variant != 4) body += bytes({hand});
            body += item + vectors;
            if (variant == 4) body += bytes({hand});
            return body + prediction;
        };
        const auto source = reply(1, 0, air); // ZigZag -1.
        const auto classicBody = classic + prefix + bytes({1}) + air + vectors + prediction;
        const auto oldPrefix = variant == 2 ? bytes({1, 0, 0, 0, 0, 1}) :
                               variant == 3 ? bytes({130, 1, 1}) : bytes({1});
        const auto oldBody = legacy + oldPrefix + bytes({1, 0}) + vectors + prediction;
        P2168BootstrapTransactionShape shape;
        std::string output;
        require(ConvertP2225InventoryTransactionToP944(source, output, nullptr) == Status::Converted &&
                output == oldBody && ConvertP2225InventoryTransactionBodyToP975(source, output) == Status::Converted &&
                output == oldBody && convertP2225InventoryTransactionToP1001(source, output) == Status::Converted &&
                output == classicBody &&
                P2225BootstrapInventoryTransactionToP2168(source, output, shape) == P2168InventoryStatus::Converted &&
                output == classicBody && shape.nonempty_items == 0, "lost empty-hand slot in transaction reply");
        require(convertP1001InventoryTransactionBodyToP2225(classicBody, output) == Status::Converted &&
                    output == source &&
                    ConvertP2168InventoryTransactionBodyToP2225(classicBody, output) == P2168TransactionStatus::Converted &&
                    output == source, "1001/2168 failed to restore a canonical empty-hand transaction");
        for (const auto& invalid : {reply(3, 0, air), reply(1, 1, air), reply(1, 0, bytes({0,0,1,0,0,0,0,0})),
                                    reply(1, 0, bytes({5,0,1,0,0,0,0,0}))}) {
            output = "unchanged";
            require(ConvertP2225InventoryTransactionToP944(invalid, output, nullptr) == Status::Unsupported &&
                    ConvertP2225InventoryTransactionBodyToP975(invalid, output) == Status::Unsupported &&
                    convertP2225InventoryTransactionToP1001(invalid, output) == Status::Unsupported &&
                    P2225BootstrapInventoryTransactionToP2168(invalid, output, shape) == P2168InventoryStatus::Unsupported &&
                    output == "unchanged", "invalid hand or item accepted for a negative slot");
        }
    }
}

void checkClassicInvalidEmptyHands() {
    const auto click = bytes({2, 0, 0, 0, 0, 255, 1});
    const auto nested1001 = legacyInputPrefix() + bytes({0, 0, 1, 0, 0, 0, 0, 1, 1});
    const auto nested2168 = std::string(32, '\0') + bytes({1, 1, 68, 1, 0, 0}) + std::string(21, '\0') +
        bytes({1, 1, 0, 0, 0}) + click;
    for (const auto& item : {bytes({0, 0, 1, 0, 0, 0, 0, 0}), bytes({0, 0, 0, 0, 7, 0, 0, 0}),
                             bytes({0, 0, 0, 0, 0, 1, 5, 0, 0}), bytes({0, 0, 0, 0, 0, 0, 0, 1, 42})}) {
        auto item1001 = item;
        if (item[5]) item1001.insert(6, 1, '\0'); // 1001 prefixes a stack network ID with its variant.
        std::string output = "unchanged";
        for (unsigned variant : {2U, 3U, 4U}) {
            const auto prefix = bytes({0, 0, 1, variant, 1, 0}) +
                (variant == 2 ? click : variant == 3 ? bytes({42, 2, 1}) : bytes({2, 1}));
            const auto tail = std::string(variant == 2 ? 27 : variant == 3 ? 24 : 12, '\0');
            require(convertP1001InventoryTransactionBodyToP2225(prefix + item1001 + tail, output) ==
                        P2225InventoryConversionStatus::Unsupported &&
                    ConvertP2168InventoryTransactionBodyToP2225(prefix + item + tail, output) ==
                        P2168TransactionStatus::Unsupported && output == "unchanged",
                    "1001/2168 slot -1 requires the entire empty item in every transaction variant");
            require(convertP1001InventoryTransactionBodyToP2225(prefix + item1001 + tail.substr(1), output) ==
                        P2225InventoryConversionStatus::Malformed &&
                    ConvertP2168InventoryTransactionBodyToP2225(prefix + item + tail.substr(1), output) ==
                        P2168TransactionStatus::Malformed && output == "unchanged",
                    "1001/2168 must finish validating the transaction after an unsupported held item");
        }
        require(convertP1001PlayerAuthInputToP2225(nested1001 + item1001 + std::string(27 + 28, '\0'), output) ==
                    PlayerAuthInputConversionStatus::Unsupported &&
                ConvertP2168PlayerAuthInputBodyToP2225(nested2168 + item + std::string(27 + 32, '\0'), output) ==
                    P2168PlayerAuthInputStatus::Unsupported && output == "unchanged",
                "1001/2168 embedded slot -1 accepted a nonempty stack");
        require(convertP1001PlayerAuthInputToP2225(nested1001 + item1001 + std::string(26, '\0'), output) ==
                    PlayerAuthInputConversionStatus::Malformed &&
                ConvertP2168PlayerAuthInputBodyToP2225(nested2168 + item + std::string(26, '\0'), output) ==
                    P2168PlayerAuthInputStatus::Malformed && output == "unchanged",
                "1001/2168 truncated embedded use must take priority over an unsupported held item");
    }
}

void checkClassicItemUse() {
    unsigned worldReads = 0;
    const auto block = [&](const auto&) -> std::optional<std::uint32_t> {
        ++worldReads;
        return std::nullopt;
    };
    const auto sample = clickAir(false, true);
    const auto source = bytes({0, 0, 1, 2, 1, 0}) + sample.classic;
    const auto expected = bytes({0, 0, 2, 0}) + sample.native;
    std::string output;
    require(convertP1001InventoryTransactionBodyToP2225(source, output, {nullptr, block}) ==
                P2225InventoryConversionStatus::Converted && output == expected && !worldReads,
            "1001 ClickAir ignores a placeholder block and preserves the empty-hand slot sentinel");
    require(ConvertP2168InventoryTransactionBodyToP2225(source, output, {{}, block}) ==
                P2168TransactionStatus::Converted && output == expected && !worldReads,
            "2168 ClickAir ignores a placeholder block and preserves the empty-hand slot sentinel");

    auto tail1001 = sample.classic;
    tail1001[0] = '\1';
    tail1001[6] = '\x0c';
    const auto embeddedExpected = nativeInputPrefix() + bytes({0, 0, 0}) + sample.native + std::string(32, '\0');
    const auto input1001 = legacyInputPrefix() + bytes({0, 0}) + tail1001 + std::string(28, '\0');
    require(convertP1001PlayerAuthInputToP2225(input1001, output, {nullptr, block}) ==
                PlayerAuthInputConversionStatus::Converted && output == bytes({0x90, 1}) + embeddedExpected && !worldReads,
            "1001 embedded ClickAir follows the same no-block policy");
    const auto input2168 = std::string(32, '\0') + bytes({1, 1, 68, 1, 0, 0}) + std::string(21, '\0') +
        bytes({1, 1, 0, 0, 0}) + sample.classic + std::string(32, '\0');
    require(ConvertP2168PlayerAuthInputBodyToP2225(input2168, output, {{{}, block}, {}}) ==
                P2168PlayerAuthInputStatus::Converted && output == embeddedExpected && !worldReads,
            "2168 embedded ClickAir follows the same no-block policy");

    for (const auto action : {0U, 1U}) {
        const auto release = bytes({0, 0, 1, 4, 1, 0, action * 2, 1}) + std::string(20, '\0');
        const auto releaseExpected = bytes({0, 0, 4, 0, action * 2, 1}) + std::string(21, '\0');
        require(convertP1001InventoryTransactionBodyToP2225(release, output, {nullptr, block}) ==
                    P2225InventoryConversionStatus::Converted && output == releaseExpected &&
                ConvertP2168InventoryTransactionBodyToP2225(release, output, {{}, block}) ==
                    P2168TransactionStatus::Converted && output == releaseExpected && !worldReads,
                "1001/2168 Release/Consume inserts the native hand byte after the head vector");
    }
}

void checkItemBreakParticles() {
    using Status = P975LevelEventStatus;
    const auto resolve = [](std::int16_t id) -> std::optional<std::int16_t> {
        if (id == 275) return 5;
        if (id == -275) return -5;
        if (id == 276) return 0;
        return std::nullopt;
    };
    // IconCrack (0x400e) at (1, -2, 3). The high half of the signed data holds the item ID.
    const auto prefix = bytes({0x9c, 0x80, 2, 0, 0, 0x80, 0x3f, 0, 0, 0, 0xc0, 0, 0, 0x40, 0x40});
    const auto source = prefix + bytes({0x80, 0x80, 0x98, 0x11});
    const auto expected = prefix + bytes({0x80, 0x80, 0x28});
    std::string output;
    const auto convert = [&](std::string_view body) {
        return ConvertP2225LevelEventForLegacy(body, output, ProjectP2225BlockNetworkIdToP975, resolve);
    };
    require(convert(prefix + bytes({0xff, 0xff, 0x97, 0x11})) == Status::Converted &&
                output == prefix + bytes({0xff, 0xff, 0x27}) &&
                convert(source) == Status::Converted && output == expected,
            "IconCrack maps signed item IDs and preserves the event and position");
    for (const auto& invalid : {bytes({0}), bytes({0xa6, 4}), // Zero and an ID in the auxiliary half.
                                bytes({0x82, 0x80, 0x98, 0x11}), // 275 with auxiliary value 1.
                                bytes({0x80, 0x80, 0xa0, 0x11}), // 276 maps to the empty-stack sentinel.
                                bytes({0x80, 0x80, 0xa8, 0x11})}) { // 277 has no mapping.
        require(convert(prefix + invalid) == Status::Unsupported && output == expected,
                "IconCrack requires a mapped nonzero item ID and zero auxiliary value");
    }
    for (std::size_t size = 0; size < source.size(); ++size)
        require(convert(std::string_view(source).substr(0, size)) == Status::Malformed && output == expected,
                "truncated IconCrack must leave output unchanged");
    for (auto offset : {3, 7, 11}) {
        auto invalid = source;
        invalid.replace(offset, 4, "\0\0\x80\x7f"sv);
        require(convert(invalid) == Status::Malformed && output == expected,
                "IconCrack positions must be finite on every axis");
    }
    require(convert(source + '\0') == Status::Malformed && output == expected &&
                ConvertP2225LevelEventToP975(source, output) == Status::Unsupported && output == expected &&
                ConvertP2225LevelEventToP2168(source, output) == LegacyLevelEventStatus::kUnsupported &&
                output == expected,
            "trailing bytes and missing item registries cannot produce particle output");
    output.clear();
    require(PrepareP1001Notification(25, source, output, resolve) == P1001NotificationStatus::Converted &&
                output == expected && PrepareP1001Notification(25, source, output) == P1001NotificationStatus::Omitted &&
                output == expected,
            "1001 resolves IconCrack through the notification's item registry");
}

void checkUseFeedback() {
    const auto item = [](std::int16_t id) -> std::optional<std::int16_t> {
        return id == 275 ? std::optional<std::int16_t>{5} : std::nullopt;
    };
    constexpr auto feed = "\x21\x39\x80\x80\x98\x11\0"sv;
    std::string targetFeed = bytes({33, 57});
    wire::appendVarUInt32(targetFeed, 5U << 17);
    std::string output;
    for (const auto position : {ActorEventPosition::Omitted, ActorEventPosition::Optional}) {
        require(ProjectActorEvent(feed, output, position, item, p975_gameplay::actorEvent) &&
                    output == (position == ActorEventPosition::Optional ? targetFeed + '\0' : targetFeed),
                "Feed maps the item identity and uses the target's position layout");
    }
    const auto wrongAux = bytes({33, 57, 0x82, 0x80, 0x98, 0x11, 0});
    require(!ProjectActorEvent(wrongAux, output, ActorEventPosition::Optional, item, p975_gameplay::actorEvent) &&
                !ProjectActorEvent(feed.substr(0, feed.size() - 1), output, ActorEventPosition::Optional, item,
                                  p975_gameplay::actorEvent) && output == targetFeed + '\0',
            "Feed must not invent an auxiliary value or accept truncation");
    const auto chicken = [](std::int16_t id) -> std::optional<std::int16_t> {
        return id == 275 ? std::optional{id} : std::nullopt;
    };
    require(PrepareP1001Notification(27, feed, output, chicken) == P1001NotificationStatus::Preserved &&
                PrepareP1001Notification(27, feed, output) == P1001NotificationStatus::Omitted,
            "1001 only preserves a packed Feed item known to its registry");
    constexpr auto completed = "\x13\x01\x01\0\0\0"sv;
    require(ProjectCompletedItemUse(completed, output, item) && output == bytes({5, 0, 1, 0, 0, 0}) &&
                !ProjectCompletedItemUse(completed.substr(1), output, item) &&
                !ProjectCompletedItemUse("\x13\x01\x11\0\0\0"sv, output, item) &&
                PrepareP1001Notification(142, completed, output, chicken) == P1001NotificationStatus::Converted &&
                output == completed, "item completion preserves the method and validates exact packet boundaries");
    require(ConvertEarlyActorJumpRequest("\x21\x01\0"sv, output, 33) &&
                ValidateLegacyOptionalRequest(27, output, 33) &&
                !ConvertEarlyActorJumpRequest("\x20\x01\0"sv, output, 33) &&
                !ConvertEarlyActorJumpRequest(feed.substr(0, feed.size() - 1), output, 33) &&
                !ValidateLegacyOptionalRequest(27, feed, 33),
            "only the authenticated player's plain Jump is admitted as an inbound actor event");
}

} // namespace

void runLegacyItemUseTests() {
    checkEarlyItemUse();
    checkLegacyWorldUse();
    checkTransactionReplyHeaders();
    checkUseItemReplies();
    checkOffhandFeedback();
    checkEmptyHandReplies();
    checkClassicInvalidEmptyHands();
    checkClassicItemUse();
    checkItemBreakParticles();
    checkUseFeedback();
}

} // namespace magicstar::tests
