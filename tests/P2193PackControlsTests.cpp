#include "MagicStar/PacketAdapters/P2193/P2193PackControls.h"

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

} // namespace

void runP2193PackControlsTests() {
    using namespace packet_adapters;

    static_assert(IsP2193EarlyPackControlRequest(323) && IsP2193EarlyPackControlRequest(340));
    static_assert(IsP2193PlayPackControlRequest(329) && !IsP2193EarlyPackControlRequest(329));
    static_assert(!IsP2193PlayPackControlRequest(323) && !IsP2193PlayPackControlRequest(340));
    static_assert(!IsP2193EarlyPackControlRequest(323 | (1U << 10)) &&
                  !IsP2193PlayPackControlRequest(329 | (1U << 12)));

    constexpr std::string_view options[] = {
        "\0\0"sv, "\0\1\0"sv, "\0\1\1"sv,
        "\1\0\0"sv, "\1\0\1\0"sv, "\1\0\1\1"sv,
        "\1\1\0"sv, "\1\1\1\0"sv, "\1\1\1\1"sv,
        "\1\2\0"sv, "\1\2\1\0"sv, "\1\2\1\1"sv,
        "\1\3\0"sv, "\1\3\1\0"sv, "\1\3\1\1"sv,
    };
    for (const auto body : options) {
        require(ValidateP2193PackControlRequest(323, body), "canonical optional client options must pass");
        require(!ValidateP2193PackControlRequest(323, body.substr(0, body.size() - 1)) &&
                    !ValidateP2193PackControlRequest(323, std::string(body) + '\0'),
                "client options must have a complete body");
    }
    require(!ValidateP2193PackControlRequest(323, "\1\4\0"sv) &&
                !ValidateP2193PackControlRequest(323, "\2\0\0"sv) &&
                !ValidateP2193PackControlRequest(323, "\0\2\0"sv) &&
                !ValidateP2193PackControlRequest(323, "\0\1\2"sv),
            "client options must use supported graphics modes and canonical booleans");
    require(ValidateP2193PackControlRequest(340, {}) && !ValidateP2193PackControlRequest(340, "\0"sv),
            "ready for validation has an empty body");

    const auto packId = "\x88\x77\x66\x55\x44\x33\x22\x11\0\xff\xee\xdd\xcc\xbb\xaa\x99"s;
    const auto setting = packId + "\6volume";
    constexpr std::string_view values[] = {
        "\0\0\0\xa8\xc0"sv, "\1\1"sv, "\2\6banana"sv, "\3\2\1a\1b"sv, "\3\0"sv,
    };
    for (const auto value : values) {
        const auto body = setting + std::string(value);
        require(ValidateP2193PackControlRequest(329, body), "all four 2193 setting types must pass");
        require(!ValidateP2193PackControlRequest(329, std::string_view(body).substr(0, body.size() - 1)) &&
                    !ValidateP2193PackControlRequest(329, body + '\0'),
                "a pack setting must have a complete body");
    }

    const auto maxName = packId + "\x80\1" + std::string(128, 'x');
    const auto longName = packId + "\x81\1" + std::string(129, 'x');
    require(ValidateP2193PackControlRequest(329, maxName + "\1\1"s) &&
                ValidateP2193PackControlRequest(329, maxName + "\3\0"s) &&
                !ValidateP2193PackControlRequest(329, longName + "\1\1"s) &&
                !ValidateP2193PackControlRequest(329, longName + "\3\0"s),
            "the 128-byte name limit applies to scalar and list settings");
    require(!ValidateP2193PackControlRequest(329, setting + "\0\0\0\x80\x7f"s) &&
                !ValidateP2193PackControlRequest(329, setting + "\0\0\0\xc0\x7f"s) &&
                !ValidateP2193PackControlRequest(329, setting + "\1\2"s) &&
                !ValidateP2193PackControlRequest(329, setting + "\4\0"s),
            "pack settings must have finite numbers, canonical booleans and known value types");
    require(!ValidateP2193PackControlRequest(329, setting + "\3\xff\xff\xff\xff\x0f"s) &&
                !ValidateP2193PackControlRequest(329, setting + "\3\2\4ab\0"s),
            "all list lengths must fit the body");

    constexpr auto featurePairs = "\2\36minecraft:single_block_feature\27{\"type\":\"single_block\"}"
                                  "\25example:opaque_binary\3\1\0\x7f"sv;
    require(IsP2193PackControlNotification(191) && ValidateP2193PackControlNotification(191, "\0"sv),
            "an empty feature registry is representable");
    require(!ValidateP2193PackControlNotification(191, featurePairs) &&
                !ValidateP2193PackControlNotification(191, {}) &&
                !ValidateP2193PackControlNotification(191, "\0\0"sv),
            "unverified generation definitions and malformed feature registries are ineligible");
    require(!IsP2193EarlyPackControlRequest(191) && !IsP2193PlayPackControlRequest(191) &&
                !ValidateP2193PackControlRequest(191, "\0"sv) &&
                !ValidateP2193PackControlNotification(340, {}),
            "pack controls must use their native directions");
}

} // namespace magicstar::tests
