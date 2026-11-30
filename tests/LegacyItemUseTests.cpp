#include "MagicStar/PacketAdapters/P1001/P1001ServerNotifications.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerAuthInput.h"
#include "MagicStar/PacketAdapters/P944/P944Gameplay.h"
#include "MagicStar/PacketAdapters/P944/P944Input.h"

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
    const P975ItemResolvers itemAccess{{}, [](std::int16_t id, std::uint32_t metadata) -> std::optional<P975NativeItem> {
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
    checkClassicItemUse();
    checkUseFeedback();
}

} // namespace magicstar::tests
