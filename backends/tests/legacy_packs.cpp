// From the repository root, use 2640 or 2651, each with its own profile include path.
// clang++ -std=c++20 -O1 -Ibackends/2640/src -Ibackends/common/src backends/tests/legacy_packs.cpp -o legacy_packs.exe
// Pure protocol state only. The server events here are synthetic, not evidence of a real client login.
#include "LegacySessionChecks.h"
#include "MagicStar/PacketAdapters/P2193ResourcePacks.h"

#include <iostream>
#include <string_view>

namespace {
using namespace std::string_view_literals;
using namespace magicstar::packet_adapters;
using Action = P2193ClientAction;
using Send = P2193ServerSend;

void resourceExchange() {
    constexpr auto complete = "\3\31resourcepackstackfinished"sv;
    constexpr auto downloaded = "\2\23downloadingfinished"sv;
    for (bool challenge : {false, true}) {
        for (bool required : {false, true}) {
            P2193ResourceExchange exchange;
            std::string info(22, '\0');
            info.front() = static_cast<char>(required);
            CHECK(!exchange.acceptServerSend(Send::Info, info));
            CHECK(exchange.receive(8, complete) == Action::Reject);
            CHECK(exchange.receive(129, "\1"sv) == Action::Reject);
            if (challenge) {
                CHECK(exchange.acceptServerSend(Send::Challenge, {}));
                CHECK(!exchange.acceptServerSend(Send::LoginSuccess, {}));
                CHECK(exchange.receive(4, "x"sv) == Action::Reject);
                CHECK(exchange.receive(4, {}) == Action::Forward);
                CHECK(exchange.receive(4, {}) == Action::Reject);
            }
            CHECK(exchange.acceptServerSend(Send::LoginSuccess, {}));
            CHECK(!exchange.acceptServerSend(Send::LoginSuccess, {}));
            CHECK(exchange.receive(129 | 0x400, "\1"sv) == Action::Reject);
            CHECK(exchange.receive(129, "\2"sv) == Action::Reject);
            CHECK(exchange.receive(129, "\1"sv) == Action::ForwardWithoutCache);
            CHECK(exchange.receive(129, "\0"sv) == Action::Reject);
            CHECK(!exchange.acceptServerSend(Send::Info, info.substr(1)));
            CHECK(exchange.acceptServerSend(Send::Info, info));
            CHECK(exchange.receive(8 | 0x400, complete) == Action::Reject);
            CHECK(exchange.receive(8, complete.substr(1)) == Action::Reject);
            CHECK(!exchange.stackConfirmed());
            if (required) {
                CHECK(exchange.receive(8, complete) == Action::Reject);
                CHECK(exchange.receive(8, downloaded) == Action::Forward);
                CHECK(exchange.receive(8, complete) == Action::Reject);
                CHECK(exchange.acceptServerSend(Send::Stack, std::string(9, '\0')));
            }
            CHECK(exchange.receive(8, complete) == Action::Forward);
            CHECK(exchange.stackConfirmed() && !exchange.resourcesOpen());
            CHECK(exchange.receive(8, complete) == Action::Reject);
        }
    }
}
} // namespace

int main() try {
    static_assert(magicstar::backend::kProtocol == 2168 || magicstar::backend::kProtocol == 2193);
    sessionMap();
    resourceExchange();
    std::cout << "OK: SessionMap profile " << magicstar::backend::kProtocol
              << "; synthetic challenge, cache negotiation, optional and required pack exchange\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
