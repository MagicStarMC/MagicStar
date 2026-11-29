#include "MagicStar/PacketAdapters/P2193/P2193EducationContent.h"

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

using namespace std::string_view_literals;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct EducationBody {
    std::uint32_t id;
    std::string_view body;
};

} // namespace

void runP2193EducationContentTests() {
    using namespace packet_adapters;

    constexpr auto labCombine = "\0\xa9\x03\x7f\xac\xd5\x03\x0c"sv;
    constexpr auto labReact = "\1\xa9\x03\x7f\xac\xd5\x03\x01"sv;
    constexpr auto createPhoto = "\xff\xff\xff\xff\xff\xff\xff\xff\x08" "camera-1\x06\xe7\x85\xa7\xe7\x89\x87"sv;
    constexpr auto photoTransfer = "\x0b" "class-photo\x0c\x89PNG\r\n\x1a\n\0\xff\xfe\x80"
                                   "\x07" "book-id\0\1\xff\xff\xff\xff\xff\xff\xff\xff\x06\xe7\x85\xa7\xe7\x89\x87"sv;
    constexpr auto settingsNoAgent = "\0\0\1\0\0\0\0\0\0\0"sv;
    constexpr auto settingsWithOverride = "\0\0\1\0\0\0\0\1\x03uri\1\0"sv;
    constexpr EducationBody requests[] = {
        {109, labCombine},
        {171, createPhoto},
        {178, "\0\0\0"sv},
        {178, "\3\2\5"sv},
    };
    for (const auto& [id, body] : requests) {
        require(IsP2193EducationRequest(id) && ValidateP2193EducationRequest(id, body),
                "supported native education requests are admitted");
        require(!ValidateP2193EducationRequest(id, body.substr(0, body.size() - 1)) &&
                    !ValidateP2193EducationRequest(id, std::string(body) + '\0'),
                "the education request must consume its entire body");
    }

    constexpr EducationBody notifications[] = {
        {89, "\0"sv},
        {89, "\x02{}"sv},
        {95, "\x1b" "wss://example.invalid/probe"sv},
        {99, photoTransfer},
        {109, labReact},
        {109, "\2\0\0\0\0"sv},
        {137, settingsNoAgent},
        {137, settingsWithOverride},
        {150, "\0\1"sv},
        {195, "\1\0\x04test"sv},
        {195, "\0\x05" "error\x04test"sv},
        {304, "\1\x89\x80\x80\x80\x80\x20"sv},
    };
    for (const auto& [id, body] : notifications) {
        require(IsP2193EducationNotification(id) && ValidateP2193EducationNotification(id, body),
                "supported native education notifications keep their body");
        require(!ValidateP2193EducationNotification(id, body.substr(0, body.size() - 1)) &&
                    !ValidateP2193EducationNotification(id, std::string(body) + '\0'),
                "the education notification must consume its entire body");
    }

    require(!ValidateP2193EducationRequest(109, labReact) &&
                !ValidateP2193EducationRequest(109, "\0\0\0\0\x0d"sv) &&
                !ValidateP2193EducationRequest(178, "\4\2\5"sv) &&
                !ValidateP2193EducationRequest(178, "\3\3\5"sv) &&
                !ValidateP2193EducationRequest(178, "\3\2\6"sv),
            "only the supported education actions can reach native dispatch");
    require(!ValidateP2193EducationNotification(109, "\3\0\0\0\0"sv) &&
                !ValidateP2193EducationNotification(109, "\1\0\0\0\x0d"sv) &&
                !ValidateP2193EducationNotification(150, "\0\2"sv) &&
                !ValidateP2193EducationNotification(195, "\2\0\0"sv) &&
                !ValidateP2193EducationNotification(304, "\2\x01"sv),
            "education notifications require supported enums and booleans");
    require(!ValidateP2193EducationNotification(99, "\0\0\0\3\0\0\0\0\0\0\0\0\0\0"sv) &&
                !ValidateP2193EducationNotification(99, "\0\0\0\0\3\0\0\0\0\0\0\0\0\0"sv),
            "both photo type fields must be recognized");
    require(!ValidateP2193EducationNotification(137, "\0\0\1\0\0\0\1\1\0\0\0\0"sv) &&
                !ValidateP2193EducationNotification(137, "\0\0\1\0\0\0\0\0\0\1\0\0"sv),
            "education settings keep only the options with an agreed layout");

    require(!IsP2193EducationRequest(89) && !ValidateP2193EducationRequest(89, "\0"sv) &&
                !IsP2193EducationRequest(173) && !IsP2193EducationRequest(190) &&
                !IsP2193EducationRequest(194) && !IsP2193EducationNotification(171) &&
                !ValidateP2193EducationNotification(171, createPhoto),
            "education packet direction and native route coverage are explicit");
}

} // namespace magicstar::tests
