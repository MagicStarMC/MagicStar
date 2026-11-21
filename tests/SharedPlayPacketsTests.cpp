#include "MagicStar/PacketAdapters/p2193_shared_play.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

} // namespace

void runSharedPlayPacketsTests() {
    using namespace packet_adapters;
    require(IsP2193SharedPlayNotification(108) && !IsP2193SharedPlayRequest(108),
            "scoreboard must remain server-owned");
    require(IsP2193SharedPlayNotification(100) && !IsP2193SharedPlayRequest(100)
                && !IsP2193SharedPlayNotification(101),
            "form open and form reply have different directions");
    require(!IsP2193SharedPlayNotification(164) && !IsP2193SharedPlayNotification(353),
            "pending layouts must remain outside the verified shared route");

    constexpr std::string_view absent("\x07\x00\x00", 3);
    constexpr std::string_view response("\x07\x01\x02[]\x00", 6);
    constexpr std::string_view cancel("\x07\x00\x01\x01", 4);
    constexpr std::string_view both("\x07\x01\x02[]\x01\x00", 7);
    for (auto body : {absent, response, cancel, both}) {
        require(ValidateP2193SharedPlayRequest(101, body), "known form optionals should forward");
        require(!ValidateP2193SharedPlayRequest(101, body.substr(0, body.size() - 1)),
                "truncated form reply should be discarded");
    }
    require(!ValidateP2193SharedPlayRequest(101, std::string_view("\x07\x00\x01\x02", 4)),
            "unknown cancel reason should be discarded");
    require(!ValidateP2193SharedPlayRequest(101, std::string_view("\x07\x00\x00\x00", 4)),
            "form reply must consume the complete body");
    require(ValidateP2193SharedPlayRequest(102, {}) && !ValidateP2193SharedPlayRequest(102, "x"),
            "server settings request must be empty");
    require(ValidateP2193SharedPlayRequest(60, std::string_view("\x03", 1))
                && !ValidateP2193SharedPlayRequest(60, std::string_view("\x04", 1))
                && !ValidateP2193SharedPlayRequest(60, std::string_view("\x83\x00", 2)),
            "difficulty is a canonical unsigned value from zero through three");
    for (auto id : {62U, 105U}) {
        require(IsP2193SharedPlayNotification(id)
                    && ValidateP2193SharedPlayRequest(id, std::string_view("\x0c", 1))
                    && !ValidateP2193SharedPlayRequest(id, std::string_view("\x01", 1)),
                "game type uses the supported signed enum subset in both directions");
    }
}

} // namespace magicstar::tests
