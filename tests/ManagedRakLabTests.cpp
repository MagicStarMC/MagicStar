#include "MagicStar/Native/RakLabAdmission.h"
#include "../tools/managed_raknet/native/RakFlushQueue.h"

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>

using namespace magicstar::lab;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

int main() {
    {
        std::string settings("\xfe\x06\xc1\x01\0\0\0\0", 8);
        for (int protocol : {589, 590, 594, 618, 622, 623, 630, 649, 662, 671, 685, 2193, 2225}) {
            settings[6] = static_cast<char>(protocol >> 8);
            settings[7] = static_cast<char>(protocol);
            require(usesFixedBatchCodec(settings) == (protocol == 589 || protocol == 594 || protocol == 618 ||
                    protocol == 622 || protocol == 630), "batch codec boundary");
            require(!usesFixedBatchCodec(settings + '\0'), "trailing settings bytes");
            for (size_t n = 0; n < settings.size(); ++n)
                require(!usesFixedBatchCodec(settings.substr(0, n)), "truncated settings");
        }
    }
    {
        using namespace std::chrono_literals;
        using Action = RakCloseDrain::Action;
        RakCloseDrain drain;
        const auto start = std::chrono::steady_clock::now();
        require(drain.advance(start) == Action::Notify, "first loss notification");
        require(drain.advance(start) == Action::Wait, "duplicate loss notification");
        require(drain.advance(start + 4999ms) == Action::Wait, "premature quarantine");
        require(drain.advance(start + 5s) == Action::Quarantine, "unbounded drain");
        drain = {};
        require(drain.advance(start + 6s) == Action::Notify, "replacement cannot close");
    }
    {
        RakFlushQueue writes;
        std::string calls;
        auto active = [] { return true; };
        require(writes.submit([] { return 1; }), "ticket one");
        writes.schedule([&] {
            calls += 'a';
            writes.schedule([&] { calls += 'c'; });
        });
        require(writes.submit([] { return 2; }), "ticket two");
        writes.schedule([&] { calls += 'b'; });
        writes.pump(0, active);
        require(calls.empty(), "early flush");
        writes.pump(1, active);
        require(calls == "a", "incomplete second write");
        writes.pump(2, active);
        require(calls == "abc", "ordered reentrant flush");
        require(!writes.submit([] { return -1; }), "queue failure");
        require(!writes.submit([] { return 2; }), "duplicate ticket");
    }
    {
        RakFlushQueue writes;
        bool active = true;
        int calls = 0;
        writes.schedule([&] {
            ++calls;
            writes.schedule([&] { ++calls; });
        });
        writes.pump(0, [&] { return active; });
        require(calls == 1, "unbounded synchronous reentry");
        writes.schedule([&] { active = false; });
        writes.schedule([&] { ++calls; });
        writes.pump(0, [&] { return active; });
        require(!active && calls == 2, "stale flush callback");
    }
    {
        RakFlushQueue writes;
        for (int i = 0; i < 256; ++i) require(writes.schedule([] {}), "callback limit");
        require(!writes.schedule([] {}), "callback overflow");
    }
    const std::string good =
        "online-mode=true\nallow-list=true\ntransport=nethernet\nserver-port=19132\n";
    auto parse = [](const std::string& text) {
        std::istringstream input(text);
        return netherNetBinding(input);
    };
    auto port = [&](const std::string& text) -> std::optional<std::uint16_t> {
        if (const auto binding = parse(text)) return binding->port;
        return {};
    };
    const auto defaults = parse(good);
    require(port("online-mode=true\nallow-list=false\ntransport=nethernet\nserver-port=30688\n") == 30688,
            "online BDS may explicitly disable its allow list");
    require(!port("online-mode=false\nallow-list=false\ntransport=nethernet\nserver-port=30688\n") &&
            !port("online-mode=true\nallow-list=off\ntransport=nethernet\nserver-port=30688\n"),
            "public admission still requires authentication and an unambiguous allow-list setting");
    require(defaults && defaults->address == "127.0.0.1" && defaults->joinPort(0) == 19134, "automatic endpoint");
    require(!defaults->explicitLoopback && !parse(good + "server-ip=\n")->explicitLoopback &&
            !parse(good + "server-ip=0.0.0.0\n")->explicitLoopback &&
            !parse(good + "server-ip=192.168.1.1\n")->explicitLoopback &&
            parse(good + "server-ip=127.0.0.1\n")->explicitLoopback,
            "skip public STUN only for an explicit IPv4 loopback listener");
    require(defaults->name == "Dedicated Server" && parse(good + "server-name=MS Local\n")->name == "MS Local",
            "non-empty RakNet pong even when the native server handler has no name");
    require(defaults->joinPort(50940) == 50940 && !defaults->joinPort(19132) &&
            !defaults->joinPort(19133) && !defaults->joinPort(1023), "reserved or conflicting join port");
    require(parse(good + "server-portv6=19134\n")->joinPort(0) == 19135, "skip occupied IPv6 number");
    require(NetherNetBinding{65535, 65533}.joinPort(0) == 65532, "automatic port near upper bound");
    require(!parse(good + "server-ip=127.0.0.1\nserver-ip=0.0.0.0\n"), "ambiguous address");
    require(!parse(good + "server-portv6=65536\n"), "invalid IPv6 port");
    require(port("# isolated\n" + good + "server-portv6=19133\n") == 19132, "valid lab");
    require(!port(""), "missing file");
    const auto prefix = good.substr(0, good.find("server-port="));
    for (int value : {1, 19132, 19260, 50524, 65535})
        require(port(prefix + "server-port=" + std::to_string(value)) == value, "shared IPv4 port");
    for (auto value : {"", "0", "0001", "65536", "99999999", "-1", "+80", " 80", "80 ", "80#port", "80:90"})
        require(!port(prefix + "server-port=" + value), "ambiguous or invalid port");
    for (const auto& malformed : {"online-mode=false", "allow-list=false", "transport=raknet",
                                  "server-port=19133", "online-mode=true", " online-mode = false",
                                  "allow-list:false", "transport", "server-port=19132"}) {
        require(!port(good + malformed), malformed);
    }
    for (size_t start = 0; start < good.size();) {
        auto next = good.find('\n', start) + 1;
        require(!port(good.substr(0, start) + good.substr(next)), "missing setting");
        start = next;
    }

    for (int i = 0; i < 256; ++i) {
        ListenerLifetime lifetime;
        std::atomic<int> retired{};
        auto stop = [&](uint64_t token) { retired += token == 42 ? 1 : 100; };
        if (i == 0) lifetime.seal(stop);
        std::thread shutdown([&] { lifetime.seal(stop); });
        const bool active = lifetime.publish(42, stop);
        shutdown.join();
        lifetime.seal(stop);
        require((i != 0 || !active) && lifetime.closed() && retired == 1, "stop during bind");
    }
    ListenerLifetime failed;
    require(!failed.publish(0, [](uint64_t) { std::terminate(); }) && failed.closed(), "failed bind");
    ListenerLifetime running;
    int closed = 0;
    auto stop = [&](uint64_t token) { closed += token == 8 ? 1 : 100; };
    require(running.publish(8, stop) && !running.closed() && !closed, "unexpected stop");
    running.seal(stop);
    running.seal(stop);
    require(closed == 1, "duplicate stop");
    std::cout << "Lab flush, properties and listener lifetime passed (256 shutdown races)\n";
}
