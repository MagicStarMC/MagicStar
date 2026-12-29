#include "MagicStar/PacketAdapters/P944/P944Input.h"
#include "MagicStar/PacketAdapters/P2225/P2225PlayerMovement.h"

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

// Unit direction for the fixture's 10 degree pitch and 11 degree yaw.
const auto kDerivedCamera = std::bit_cast<std::array<char, 12>>(
    std::array{-0.18791018f, -0.17364818f, 0.96671406f});
const std::string kEarlyCamera(kDerivedCamera.data(), kDerivedCamera.size());

void checkFlagEncoding() {
    for (unsigned bit = 0; bit < 66; ++bit) {
        detail::MovementFlags flags;
        flags.set(bit);
        std::string encoded;
        require(flags.write(2225, encoded) && encoded.size() == (bit < 64 ? 2 : 3), "flag list size");
        std::size_t cursor = 1;
        require(encoded[0] == 1 && wire::readVarUInt<std::uint32_t>(encoded, cursor) == bit * 2 &&
                cursor == encoded.size(), "signed input flag list");
        encoded.clear();
        if (bit == 65) {
            require(!flags.write(975, encoded), "flag 65 has no bitset representation");
            continue;
        }
        std::string expected(bit / 7, '\x80');
        expected.push_back(static_cast<char>(1U << (bit % 7)));
        require(flags.write(975, encoded) && encoded == expected, "canonical 65-bit movement mask");
    }
    auto input = legacyFrame(766);
    input.replace(34, 1, std::string(8, '\x80') + "\xc0\x03"s);
    std::string output;
    require(ConvertP121PlayerAuthInputFrameToP2225(766, input, output, {}, projectBlock) == Status::Converted,
            "movement mask spanning the last two groups");
    auto layout = validateP2225OrdinaryPlayerAuthInputBody(std::string_view(output).substr(2));
    require(layout && layout->flagsCount == 3 && layout->flags[62] && layout->flags[63] && layout->flags[64],
            "upper bits preserve order and identity");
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
        const auto& expectedCamera = protocol >= 748 ? kCamera : kEarlyCamera;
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
    for (int protocol : kP121SupportedProtocols) {
        for (unsigned mode = 0; mode <= 9; ++mode) {
            const auto frame = legacyFrame(protocol, 0, mode);
            const auto before = output;
            const auto expected = mode <= 2 || mode == 7 ? Status::Converted :
                mode == 9 ? Status::Malformed : Status::OmitFrame;
            require(ConvertP121PlayerAuthInputFrameToP2225(protocol, frame, output, {}, projectBlock) == expected &&
                        (expected == Status::Converted || output == before),
                    "legacy play mode reached BDS or changed output");
            const auto saved = output;
            require(ConvertP121PlayerAuthInputFrameToP2225(protocol, frame.substr(0, frame.size() - 1), output, {},
                        projectBlock) == Status::Malformed && output == saved,
                    "a deprecated play mode hid a truncated frame");
        }
        auto motion = legacyFrame(protocol);
        motion[35] = '\4';
        const auto saved = output;
        require(ConvertP121PlayerAuthInputFrameToP2225(protocol, motion, output, {}, projectBlock) ==
                    Status::OmitFrame && output == saved, "deprecated motion input reached BDS");
        motion[35] = '\5';
        require(ConvertP121PlayerAuthInputFrameToP2225(protocol, motion, output, {}, projectBlock) ==
                    Status::Malformed && output == saved, "unknown legacy input mode was accepted");
    }
    require(ConvertP121PlayerAuthInputFrameToP2225(685, legacyFrame(685, 1ULL << 53), output, {}, projectBlock) ==
                Status::Unsupported, "undefined legacy input flag reached the native handler");
}

void checkActorDeltaCompletion() {
    using Movement = PlayerMovementConversionStatus;
    const auto source = "\x82\1\1\0\0\x80\x3f\0\0\0\1\x40\0\1\0\0\1\xac\2"s;
    std::string output;
    require(convertP2225MoveActorDeltaToP1001(source, output) == Movement::Converted &&
            output == "\x82\1\x51\0\0\0\x80\x3f\x40"s,
            "completion lost position or rotation, or introduced a forced move");
    require(ConvertP2225MoveActorDeltaToP2168(source, output) == Movement::Converted &&
            output == source.substr(0, source.size() - 2), "2168 lost its completion flag");
    const auto before = output;
    auto malformed = source;
    malformed[malformed.size() - 3] = 2;
    require(convertP2225MoveActorDeltaToP1001(malformed, output) == Movement::Malformed &&
            convertP2225MoveActorDeltaToP1001(source.substr(0, source.size() - 1), output) == Movement::Malformed &&
            convertP2225MoveActorDeltaToP1001(source + '\0', output) == Movement::Malformed && output == before,
            "invalid completion or ticks published a partial movement");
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
                kEarlyCamera + kMove), "native action, rotation or vehicle ID was misplaced");
    require(inspectP2225PlayerMovementInputBody(std::string_view(earlier).substr(2)) == PlayerMovementInputStatus::Valid,
            "native movement inspector rejected the normalized action");

    const auto target = "\x81\x01\x79\x80\x05\x06"s; // (-65, -61, 320), face 3.
    for (int protocol : kP121SupportedProtocols) {
        const auto convert = [&](std::string_view blocks) {
            return ConvertP121PlayerAuthInputFrameToP2225(protocol,
                legacyFrame(protocol, flags, 0, {}, {}, blocks, vehicle), later, {}, projectBlock);
        };
        const auto start = '\0' + target;
        const auto crack = '\x24' + target;
        const auto stop = '\4' + target;
        const auto tail = "\1"s + kAngles + "\x01\x12"s + kMove +
            (protocol < 748 ? kEarlyCamera : kCamera) + kMove;
        require(convert('\6' + start + crack + '\4') == Status::Converted &&
                later.ends_with("\0\0\1\3"s + start + crack + stop + tail) &&
                inspectP2225PlayerMovementInputBody(std::string_view(later).substr(2)) == PlayerMovementInputStatus::Valid,
                "StopBreak lost its in-frame target or moved the vehicle tail");
        std::string noBlocks;
        require(ConvertP121PlayerAuthInputFrameToP2225(protocol,
                    legacyFrame(protocol, 1ULL << 45, 0, {}, {}, {}, vehicle), noBlocks, {}, projectBlock) ==
                    Status::Converted && convert("\2\4") == Status::Converted && later == noBlocks,
                "a lone StopBreak must not drop vehicle motion or reuse the previous target");
        const auto checkStop = [&](std::string blocks, const std::string& retained) {
            const auto before = later;
            const auto status = convert(blocks);
            if (protocol > 686) return status == Status::OmitFrame && later == before;
            std::string expected;
            return status == Status::Converted &&
                ConvertP121PlayerAuthInputFrameToP2225(protocol,
                    legacyFrame(protocol, flags, 0, {}, {}, retained, vehicle), expected, {}, projectBlock) ==
                    Status::Converted && expected == later;
        };
        require(checkStop('\4' + ('\2' + target) + '\4', "\2\2"s + target) &&
                checkStop('\6' + start + "\4\4", '\4' + start + '\4') &&
                checkStop('\6' + start + "\x24\x02\x04\x06\x02\x04", '\4' + start + "\x24\x02\x04\x06\x02") &&
                checkStop('\6' + start + crack.substr(0, crack.size() - 1) + "\x08\x04",
                          '\4' + start + crack.substr(0, crack.size() - 1) + "\x08"),
                "ambiguous stop changed movement or invented a target");
        const auto published = later;
        require(convert('\4' + start) == Status::Malformed && later == published,
                "StopBreak inherited a stale, ambiguous or incomplete target");
        std::string hundred;
        for (int i = 0; i < 50; ++i) hundred += start + '\4';
        require(convert("\xc8\1"s + hundred) == Status::Converted &&
                inspectP2225PlayerMovementInputBody(std::string_view(later).substr(2)) == PlayerMovementInputStatus::Valid,
                "exactly 100 block actions did not survive conversion");
        const auto atLimit = later;
        require(convert("\xca\1"s + hundred + start) == Status::TooLarge && later == atLimit,
                "101 block actions exceeded the native reader limit");
    }
    const auto loneStop = legacyFrame(1001, flags, 0, {}, {}, "\2\4", vehicle);
    require(convertP1001PlayerAuthInputToP2225(loneStop, later) == Status::Converted &&
            convertP1001PlayerAuthInputToP2225(legacyFrame(1001, 1ULL << 45, 0, {}, {}, {}, vehicle), earlier) ==
                Status::Converted && earlier == later, "1001 lone StopBreak rejected valid movement");
    require(convertP1001PlayerAuthInputToP2225(loneStop + 'x', later) == Status::Malformed &&
            convertP1001PlayerAuthInputToP2225(loneStop.substr(0, loneStop.size() - 1), later) == Status::Malformed &&
            earlier == later, "lone StopBreak bypassed movement tail validation");
    const auto ambiguous = legacyFrame(1001, flags, 0, {}, {}, "\6\0"s + target + "\x24\x02\x04\x06\x02\x04", vehicle);
    require(convertP1001PlayerAuthInputToP2225(ambiguous, later) == Status::OmitFrame &&
            convertP1001PlayerAuthInputToP2225(ambiguous + 'x', later) == Status::Malformed &&
            convertP1001PlayerAuthInputToP2225(ambiguous.substr(0, ambiguous.size() - 1), later) == Status::Malformed &&
            convertP1001PlayerAuthInputToP2225(legacyFrame(1001, flags, 0, {}, {}, "\xca\1", vehicle), later) ==
                Status::TooLarge && earlier == later, "1001 ambiguous dig must validate the entire tick before omission");
    require(convertP1001PlayerAuthInputToP2225(legacyFrame(1001), later) == Status::Converted &&
            inspectP2225PlayerMovementInputBody(std::string_view(later).substr(2)) == PlayerMovementInputStatus::Valid,
            "a discarded tick must not affect the next movement");
}

std::string useItem(int protocol, std::int32_t y, char action) {
    std::string use(1, action);
    if (protocol > 686) use.push_back('\0');
    use.push_back('\x0a');
    wire::appendVarUInt32(use, static_cast<std::uint32_t>(y));
    use.append("\x02\0\0\0", 4);
    use.append(24, '\0');
    use.push_back('\x7b');
    if (protocol > 686) use.push_back('\0');
    return use;
}

void checkItemUse() {
    constexpr auto flags = 1ULL << 34;
    std::string earlier;
    std::string later;
    for (auto protocol : kP121SupportedProtocols) {
        const auto clickAir = legacyFrame(protocol, flags, 0, "\0\0"s + useItem(protocol, 0, 1));
        require(ConvertP121PlayerAuthInputFrameToP2225(protocol, clickAir, later, {}, projectBlock) == Status::Converted,
                "early ClickAir required an authoritative block or misread absent transaction fields");
        for (int y : {-64, -4, -1, 0, 1, 64, 127, 128, 319}) {
            const auto use = useItem(protocol, y, 0);
            const auto frame = legacyFrame(protocol, flags, 0, "\0\0"s + use);
            const auto body = "\0\x02\0"s + use;
            P975PlayerAuthInputResolvers resolvers;
            int loadedY = y;
            int calls = 0;
            resolvers.transaction.block = [&](const auto& position) -> std::optional<std::uint32_t> {
                ++calls;
                if (position == std::array<std::int32_t, 3>{5, loadedY, 1}) return 456;
                return std::nullopt;
            };
            require(ConvertP121PlayerAuthInputFrameToP2225(protocol, frame, later, resolvers, projectBlock) ==
                        Status::Converted && calls == 1 &&
                    ConvertP121TransactionBodyToP2225(protocol, body, earlier, resolvers.transaction, projectBlock) ==
                        P975InventoryStatus::Converted && calls == 2,
                    "both item uses must query the clicked block exactly once");
            loadedY = y + 1;
            earlier = later = "unchanged";
            require(ConvertP121PlayerAuthInputFrameToP2225(protocol, frame, later, resolvers, projectBlock) ==
                        Status::Unsupported && calls == 3 &&
                    ConvertP121TransactionBodyToP2225(protocol, body, earlier, resolvers.transaction, projectBlock) ==
                        P975InventoryStatus::Unsupported && calls == 4 && earlier == "unchanged" && later == "unchanged",
                    "item use retried a different position or forwarded a missing block");
        }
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
    checkFlagEncoding();
    checkMovement();
    checkActorDeltaCompletion();
    checkVehicleAndBlockActions();
    checkItemUse();
    checkStackRequests();
}
} // namespace magicstar::tests
