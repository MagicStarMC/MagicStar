#include "MagicStar/PacketAdapters/P944/P944Input.h"

#include <stdexcept>

namespace magicstar::tests {
namespace {
using namespace packet_adapters;
using namespace std::string_literals;
using Status = PlayerAuthInputConversionStatus;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::optional<std::uint32_t> projectBlock(std::uint32_t native) {
    return native == 456 ? std::optional<std::uint32_t>{123} : std::nullopt;
}

const auto kAngles = "\0\0\x20\x41\0\0\x30\x41"s;
const auto kMove = "\0\0\0\0\0\0\x80\x3f"s;
const auto kCamera = "\0\0\0\0\0\0\0\0\0\0\x80\x3f"s;

std::string legacyFrame(int protocol, std::uint64_t flags = 0, unsigned playMode = 0,
                        std::string_view use = {}, std::string_view stack = {},
                        std::string_view blocks = {}, std::string_view vehicle = {}) {
    auto frame = "\x90\x01"s + kAngles + std::string(12, '\0') + kMove + std::string(4, '\0');
    binary::appendVarUInt(frame, flags);
    frame.push_back('\3');
    wire::appendVarUInt32(frame, playMode);
    frame.push_back('\2');
    if (protocol >= 748) frame += kAngles;
    else if (playMode == 4) frame += kCamera;
    frame.push_back('\x29');
    frame.append(12, '\0');
    frame.append(use);
    frame.append(stack);
    if (protocol <= 686) frame.append(vehicle);
    frame.append(blocks);
    if (protocol > 686) frame.append(vehicle);
    frame.append(kMove);
    if (protocol >= 748) frame.append(kCamera);
    if (protocol >= 766) frame.append(kMove);
    return frame;
}

void checkMovement() {
    for (auto protocol : {685, 686, 712, 729, 748, 766}) {
        const auto frame = legacyFrame(protocol, 1ULL << 31);
        std::string output = "unchanged";
        require(ConvertP121PlayerAuthInputFrameToP2225(protocol, frame, output, {}, projectBlock) == Status::Converted,
                "Wave 3 ordinary movement failed");
        const auto body = std::string_view(output).substr(2);
        auto layout = validateP2225OrdinaryPlayerAuthInputBody(body);
        require(layout && layout->flagsCount == 1 && layout->flags[31] && layout->inputMode == 3 &&
                layout->interactionModel == 2 && body.substr(37, 8) == kAngles,
                "movement flags, gamepad mode or early look angles changed");
        const auto expectedCamera = protocol >= 748 ? kCamera : std::string(12, '\0');
        require(body.ends_with(kMove + expectedCamera + kMove), "movement tail normalization is misaligned");
        require(ConvertP121PlayerAuthInputFrameToP2225(protocol, frame.substr(0, frame.size() - 1), output, {},
                    projectBlock) == Status::Malformed && std::string_view(output).substr(2) == body,
                "truncated movement was accepted or modified output");
        require(ConvertP121PlayerAuthInputFrameToP2225(protocol, frame + '\0', output, {}, projectBlock) ==
                    Status::Malformed, "trailing movement bytes were accepted");
    }

    std::string output;
    const auto movedFlags = legacyFrame(748, (1ULL << 53) | (1ULL << 56));
    require(ConvertP121PlayerAuthInputFrameToP2225(748, movedFlags, output, {}, projectBlock) == Status::Converted,
            "748 camera and spin flags failed");
    auto layout = validateP2225OrdinaryPlayerAuthInputBody(std::string_view(output).substr(2));
    require(layout && layout->flagsCount == 2 && !layout->flags[53] && layout->flags[54] && layout->flags[57],
            "748 flags were confused with StartUsingItem");
    auto bit64 = legacyFrame(766);
    bit64.replace(34, 1, std::string(9, '\x80') + '\x02');
    require(ConvertP121PlayerAuthInputFrameToP2225(766, bit64, output, {}, projectBlock) == Status::Converted,
            "766 no longer recognizes bit 64");
    layout = validateP2225OrdinaryPlayerAuthInputBody(std::string_view(output).substr(2));
    require(layout && layout->flagsCount == 1 && layout->flags[64], "766 lost the highest known input flag");
    require(ConvertP121PlayerAuthInputFrameToP2225(729, legacyFrame(729, 0, 4), output, {}, projectBlock) ==
                Status::Unsupported, "legacy Reality gaze was treated as ordinary movement");
    require(ConvertP121PlayerAuthInputFrameToP2225(685, legacyFrame(685, 1ULL << 53), output, {}, projectBlock) ==
                Status::Unsupported, "undefined legacy input flag reached the native handler");
}

void checkVehicleAndBlockActions() {
    const auto vehicle = kAngles + '\x12';
    const auto actions = "\x02\0\x0a\x03\x02\x04"s;
    constexpr auto flags = (1ULL << 35) | (1ULL << 45);
    std::string earlier;
    std::string later;
    require(ConvertP121PlayerAuthInputFrameToP2225(685, legacyFrame(685, flags, 0, {}, {}, actions, vehicle), earlier,
                {}, projectBlock) == Status::Converted &&
            ConvertP121PlayerAuthInputFrameToP2225(712, legacyFrame(712, flags, 0, {}, {}, actions, vehicle), later,
                {}, projectBlock) == Status::Converted && earlier == later,
            "early vehicle and block actions did not produce identical native fields");
    require(earlier.ends_with("\0\0\x01\x01\0\x0a\x03\x02\x04\x01"s + kAngles + "\x01\x12"s + kMove +
                std::string(12, '\0') + kMove), "native action, rotation or vehicle ID was misplaced");
    require(inspectP2225PlayerMovementInputBody(std::string_view(earlier).substr(2)) == PlayerMovementInputStatus::Valid,
            "native movement inspector rejected the normalized action");
}

std::string useItem(int protocol, bool embedded, bool clicksAir) {
    auto use = embedded ? "\0\0"s : "\0\x02\0"s;
    use.push_back(clicksAir ? '\1' : '\0');
    if (protocol > 686) use.push_back('\0');
    use.append("\x0a\x02\x02\0\0\0", 6); // Y=1 as signed zigzag, Y=2 as unsigned.
    use.append(24, '\0');
    use.push_back('\x7b');
    if (protocol > 686) use.push_back('\0');
    return use;
}

void checkItemUse() {
    constexpr auto flags = 1ULL << 34;
    std::string earlier;
    std::string later;
    for (auto protocol : {685, 712, 766}) {
        const auto clickAir = legacyFrame(protocol, flags, 0, useItem(protocol, true, true));
        require(ConvertP121PlayerAuthInputFrameToP2225(protocol, clickAir, later, {}, projectBlock) == Status::Converted,
                "early ClickAir required an authoritative block or misread absent transaction fields");
        P975PlayerAuthInputResolvers resolvers;
        resolvers.transaction.block = [](const std::array<std::int32_t, 3>& position) -> std::optional<std::uint32_t> {
            return position == std::array<std::int32_t, 3>{5, 1, 1} ? std::optional<std::uint32_t>{456} : std::nullopt;
        };
        require(ConvertP121PlayerAuthInputFrameToP2225(protocol,
                    legacyFrame(protocol, flags, 0, useItem(protocol, true, false)), later, resolvers, projectBlock) ==
                    Status::Converted, "embedded signed Y did not resolve an authoritative block");
        const auto clickBlock = useItem(protocol, false, false);
        require(ConvertP121TransactionBodyToP2225(protocol, clickBlock, earlier, resolvers.transaction, projectBlock) ==
                    P975InventoryStatus::Unsupported, "standalone unsigned Y was treated as signed");
        resolvers.transaction.block = [](const std::array<std::int32_t, 3>& position) -> std::optional<std::uint32_t> {
            return position == std::array<std::int32_t, 3>{5, 2, 1} ? std::optional<std::uint32_t>{456} : std::nullopt;
        };
        require(ConvertP121TransactionBodyToP2225(protocol, clickBlock, earlier, resolvers.transaction, projectBlock) ==
                    P975InventoryStatus::Converted, "standalone unsigned Y did not resolve its authoritative block");
    }
}

void checkStackRequests() {
    const auto prefix = "\1\1\x05\x02\x1b"s; // One Consume action, count 2, container 27.
    const auto suffix = "\x03\x06\0\0\0\0\0"s;
    constexpr auto flags = 1ULL << 36;
    for (auto protocol : {685, 686, 712, 729, 748, 766}) {
        const auto containerSuffix = std::string(protocol <= 686 ? 0 : protocol == 712 ? 4 : 1, '\0');
        const auto request = prefix + containerSuffix + suffix;
        std::string translated;
        require(ConvertP121ItemStackRequestBodyToP2225(protocol, '\1' + request, translated, {}, projectBlock) ==
                    ItemStackRequestConversionStatus::Converted &&
                translated == "\1\1\1\x05\x05\x02\x1b\0\x03\x03\0\0\0\0\0\0\0\0"s,
                "standalone early container or stack ID conversion failed");
        const auto frame = legacyFrame(protocol, flags, 0, {}, request);
        require(ConvertP121PlayerAuthInputFrameToP2225(protocol, frame, translated, {}, projectBlock) == Status::Converted,
                "embedded stack request did not stop at the movement tail");
        require(ConvertP121PlayerAuthInputFrameToP2225(protocol, frame.substr(0, frame.size() - 3), translated, {},
                    projectBlock) == Status::Malformed, "truncated embedded stack request frame was accepted");
    }
}
} // namespace

void RunP121MovementWave3Tests() {
    checkMovement();
    checkVehicleAndBlockActions();
    checkItemUse();
    checkStackRequests();
}
} // namespace magicstar::tests
