#include "MagicStar/PacketAdapters/P2193/P2193Camera.h"

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P121/P121Camera.h"
#include "MagicStar/PacketAdapters/P975/P975Camera.h"
#include "MagicStar/PacketAdapters/P975/P975Gameplay.h"

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace std::string_literals;
using namespace std::string_view_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void appendString(std::string& body, std::string_view text) {
    packet_adapters::wire::appendVarUInt32(body, static_cast<std::uint32_t>(text.size()));
    body.append(text);
}

void requireCompleteNotification(std::uint32_t id, std::string_view body) {
    using packet_adapters::ValidateP2193CameraNotification;
    require(ValidateP2193CameraNotification(id, body), "valid native camera notification");
    for (std::size_t size = 0; size < body.size(); ++size) {
        require(!ValidateP2193CameraNotification(id, body.substr(0, size)), "truncated camera body");
    }
    require(!ValidateP2193CameraNotification(id, std::string(body) + '\0'), "trailing camera body bytes");
}

} // namespace

void runP2193CameraTests() {
    using namespace packet_adapters;

    for (std::uint32_t id = 0; id <= 0x3ffU; ++id) {
        const bool notification = id == 73 || id == 198 || id == 300 || id == 316 ||
                                  id == 320 || id == 338 || id == 339;
        require(IsP2193CameraNotification(id) == notification && IsP2193CameraRequest(id) == (id == 321),
                "camera packets have specific native directions");
    }

    constexpr auto zero = "\0"sv;
    constexpr auto quarter = "\0\0\x80\x3e"sv;
    constexpr auto half = "\0\0\0\x3f"sv;
    constexpr auto one = "\0\0\x80\x3f"sv;
    constexpr auto negative = "\0\0\x80\xbf"sv;
    constexpr auto negative_handle = "\x67\x45\x23\x01\xef\xcd\xab\x89"sv;

    for (const auto body : {"\x42\xc2\x01"sv, "\x86\x80\x80\x80\x80\x40\xa2\x80\x80\x80\x80\x80\x80\x04"sv,
                            "\x01\x02"sv, "\x5e\x04"sv}) {
        requireCompleteNotification(73, body);
    }
    requireCompleteNotification(198, zero);
    std::string presets(1, '\2');
    appendString(presets, "example:base");
    appendString(presets, "");
    presets.append(22, '\0');
    appendString(presets, "example:child");
    appendString(presets, "example:base");
    presets.append(18, '\0');
    const auto aim_mode = presets.size() + 3;
    presets.append("\1\0\1\1\0\0\1\4\1\1"sv); // Aim assist, control scheme, inherited rotation
    presets.append(negative);
    presets.append(one);
    requireCompleteNotification(198, presets);
    auto unknown_mode = presets;
    unknown_mode[aim_mode] = '\2';
    require(!ValidateP2193CameraNotification(198, unknown_mode), "unknown preset aim mode");

    requireCompleteNotification(300, std::string(9, '\0'));
    std::string instruction = "\1\x01\0\0\0\1\x1f"s; // Second preset and easing
    instruction.append(half);
    instruction.append("\0\0\0\0\0\1\0\1\1\1\1\1"sv); // Set defaults, clear, fade and fade timing
    instruction.append(half);
    instruction.append(one);
    instruction.append(half);
    instruction.push_back('\1'); // Color
    instruction.append(one);
    instruction.append(half);
    instruction.append(quarter);
    instruction.append("\1\0"sv); // Target, no center offset
    instruction.append(negative_handle);
    instruction.append("\1\1\1"sv); // Remove target and FOV
    instruction.append(one);
    instruction.append(half);
    appendString(instruction, "out_sine");
    instruction.push_back('\1'); // Clear FOV
    const auto spline_flag = instruction.size();
    instruction.push_back('\1');
    instruction.append(one);
    instruction.append("\1\1"sv); // Linear, one control point
    for (const auto component : {one, half, negative}) instruction.append(component);
    instruction.push_back('\1'); // A progress frame
    instruction.append(half);
    instruction.append(one);
    appendString(instruction, "linear");
    instruction.push_back('\1'); // A rotation frame
    for (const auto component : {one, half, negative, half}) instruction.append(component);
    appendString(instruction, "in_out_cubic");
    const auto identifier = instruction.size();
    appendString(instruction, "example:path");
    instruction.push_back('\1'); // Load from JSON
    const auto attachment = instruction.size();
    instruction.push_back('\1');
    instruction.append(negative_handle);
    instruction.append("\1\1"sv); // Detach
    requireCompleteNotification(300, instruction);
    std::string projected;
    require(ConvertP2225GameplayToP975(300, instruction, projected) == P975GameplayStatus::Converted &&
            projected == instruction, "975 must preserve the named spline and trailing attachment");
    const auto detached_path = instruction.substr(0, spline_flag) + '\0' + instruction.substr(attachment);
    require(ConvertLegacyCameraInstruction(924, instruction, 2, projected) && projected == detached_path,
            "924 cannot load by name but must retain the remaining instructions");
    require(ConvertLegacyCameraInstruction(924, detached_path, 2, projected) && projected == detached_path,
            "924 does not strip attachment bytes when no curve is present");
    auto inline_path = instruction;
    inline_path[attachment - 1] = '\0';
    require(ConvertLegacyCameraInstruction(924, inline_path, 2, projected) &&
            projected == instruction.substr(0, identifier) + instruction.substr(attachment),
            "924 inline curve loses only the identifier and load flag");
    for (std::size_t n = 0; n < instruction.size(); ++n) {
        projected = "unchanged";
        require(!ConvertLegacyCameraInstruction(924, std::string_view(instruction).substr(0, n), 2, projected) &&
                projected == "unchanged", "truncated attachment cannot publish a partial instruction");
    }
    auto unknown_easing = instruction;
    unknown_easing[unknown_easing.find("out_sine")] = 'x';
    require(!ValidateP2193CameraNotification(300, unknown_easing), "unknown easing name");

    std::string aim_assist;
    appendString(aim_assist, std::string(128, 'x'));
    for (const auto component : {one, one, half}) aim_assist.append(component);
    aim_assist.append("\1\0\1"sv); // Distance, set, debug
    requireCompleteNotification(316, aim_assist);
    aim_assist[aim_assist.size() - 2] = '\1';
    requireCompleteNotification(316, aim_assist);
    aim_assist[aim_assist.size() - 2] = '\2';
    require(!ValidateP2193CameraNotification(316, aim_assist), "unknown camera aim assist action");
    require(!ValidateP2193CameraNotification(316, "\0\0\0\x80\x7f\0\0\0\0\0\0\0\0\0\0\0"sv),
            "camera coordinates must be finite");

    std::string aim_presets(1, '\1');
    appendString(aim_presets, "example:category");
    for (unsigned list = 0; list < 4; ++list) {
        aim_presets.push_back('\1');
        appendString(aim_presets, "example:target");
        aim_presets.append("\x80\0\0\x80"sv);
    }
    aim_presets.append("\1\0\0\0\x80\1\xff\xff\xff\x7f\1"sv); // Defaults and one preset
    appendString(aim_presets, "example:preset");
    for (unsigned list = 0; list < 5; ++list) {
        aim_presets.push_back('\1');
        appendString(aim_presets, "example:exclusion");
    }
    aim_presets.push_back('\1');
    appendString(aim_presets, "example:item");
    appendString(aim_presets, "example:category");
    aim_presets.push_back('\1');
    appendString(aim_presets, "example:category");
    aim_presets.push_back('\1');
    appendString(aim_presets, "example:category");
    for (const char operation : {'\0', '\1'}) {
        requireCompleteNotification(320, aim_presets + operation);
    }
    require(!ValidateP2193CameraNotification(320, aim_presets + '\2'), "unknown registry operation");

    requireCompleteNotification(338, zero);
    std::string definitions(1, '\2');
    appendString(definitions, "example:path");
    definitions.append(one);
    appendString(definitions, "linear");
    wire::appendVarUInt32(definitions, 128);
    const auto controls = definitions.size();
    definitions.append(128 * 12, '\0');
    definitions.push_back('\2');
    const auto alpha = definitions.size();
    definitions.append(half).append(quarter).push_back('\0');
    definitions.append(one).append(one).push_back('\1');
    appendString(definitions, "in_out_sine");
    definitions.push_back('\1');
    definitions.append(half).append(one).append(negative).append(half).push_back('\1');
    appendString(definitions, "linear");
    appendString(definitions, "x:y");
    definitions.append(one);
    appendString(definitions, "catmullrom");
    definitions.append(3, '\0');
    requireCompleteNotification(338, definitions);
    require(ConvertP2225CameraSplineToP975(definitions, projected) == CameraPresetsStatus::Converted &&
            projected == definitions, "legacy directory preserves multiple curves and optional easing");
    auto invalid = [&](std::size_t at, std::string_view replacement) {
        auto body = definitions;
        body.replace(at, replacement.size(), replacement);
        require(!ValidateP2193CameraNotification(338, body) &&
                ConvertP2225CameraSplineToP975(body, projected) == CameraPresetsStatus::Malformed &&
                projected == definitions, "invalid directory cannot replace a validated camera path");
    };
    invalid(definitions.find(':'), "-");
    invalid(definitions.find("linear"), "x");
    invalid(definitions.find("linear") - 5, negative);
    invalid(controls, "\0\0\x80\x7f"sv);
    invalid(alpha, "\0\0\0\x40"sv);
    invalid(alpha + 4, negative);
    invalid(alpha + 8, "\2"sv);
    invalid(definitions.find("in_out_sine"), "x");
    require(!ValidateP2193CameraNotification(338, "\xff\xff\xff\xff\x0f"sv),
            "unbounded directory count cannot fit its body");
    std::string large = "\1\3x:y\0\0\0\0\6linear"s;
    wire::appendVarUInt32(large, 5500);
    large.append(5500 * 12 + 2, '\0');
    require(ValidateCameraSplineDefinitions(large) &&
            InspectP2168CameraSpline(large) == P2168OptionalBootstrapStatus::kTooLarge &&
            !ValidateP2193CameraNotification(338, large),
            "a complete optional directory can exceed the local inspection budget");

    requireCompleteNotification(339, zero);
    requireCompleteNotification(339, "\1\0\0\0\x80\xff\xff\xff\x7f\x78\x56\x34\x12\xff\xff\xff\xff"sv);
    require(!ValidateP2193CameraNotification(339, "\xff\xff\xff\xff\x0f"sv), "priority count must fit its body");
    require(!ValidateP2193CameraNotification(339, "\x80\0"sv), "count must use its canonical encoding");
    require(!ValidateP2193CameraNotification(321, "\0\1\0"sv), "client camera aim assist cannot be sent to client");

    constexpr auto clear_request = "\xc1\x02\0\1\0"sv;
    require(ValidateP2193CameraRequest(clear_request), "native primary aim assist clear request");
    require(ValidateP2193CameraRequest("\xc1\x02\1a\0\1"sv), "native primary aim assist set request");
    for (std::size_t size = 0; size < clear_request.size(); ++size) {
        require(!ValidateP2193CameraRequest(clear_request.substr(0, size)), "truncated client camera request");
    }
    require(!ValidateP2193CameraRequest("\xc1\x0a\0\1\0"sv) &&
                !ValidateP2193CameraRequest("\xc1\x02\0\2\0"sv) &&
                !ValidateP2193CameraRequest("\xc1\x02\0\1\2"sv) &&
                !ValidateP2193CameraRequest("\xc1\x02\0\1\0\0"sv) &&
                !ValidateP2193CameraRequest("\x21\x04\0\0"sv),
            "camera request requires its precise primary header, action, bool and frame length");
}

} // namespace magicstar::tests
