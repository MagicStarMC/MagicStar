// clang++ -std=c++20 -O2 -DNDEBUG -Isrc tests/bench/IngressLookup.cpp -o ingress-bench.exe
// Use the same source with -I<baseline>/src for a before/after comparison.
#include "MagicStar/Runtime/IngressConnections.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
using namespace magicstar;
struct Peer {};
struct Record {
    std::weak_ptr<Peer> peer;
    SessionIdentity identity;
    std::uint64_t sequence{};
    int protocol{};
};
using Ledger = IngressConnections<Peer, Record>;

void measure(int count) {
    Ledger ledger;
    std::vector<Ledger::Selection> routes;
    for (int i = 0; i < count; ++i) {
        auto peer = std::make_shared<Peer>();
        const auto suffix = std::to_string(i);
        const int protocol = i % 2 ? 2259 : 2193;
        SessionIdentity id = i % 2 ? SessionIdentity{"nethernet:0:example-endpoint-" + suffix, "ice-path-" + suffix}
                                   : SessionIdentity{"raknet:123456789100" + suffix, "192.0.2.1:19132#" + suffix};
        const auto sequence = ledger.bind(peer, {{}, id, 0, protocol});
        routes.push_back({protocol, sequence.value(), peer, id});
    }
    constexpr unsigned operations = 1 << 19;
    auto run = [&](auto lookup) {
        std::array<double, 9> samples{};
        for (auto& sample : samples) {
            std::uint64_t sum = 0;
            const auto start = std::chrono::steady_clock::now();
            for (unsigned i = 0; i < operations; ++i) {
                auto* match = lookup(routes[i & (count - 1)]);
                if (!match) throw std::runtime_error("lost route");
                sum += match->sequence;
            }
            const auto elapsed = std::chrono::steady_clock::now() - start;
            if (sum != std::uint64_t(operations) * (count + 1) / 2) throw std::runtime_error("wrong route");
            sample = std::chrono::duration<double, std::nano>(elapsed).count() / operations;
        }
        std::sort(samples.begin(), samples.end());
        return samples[samples.size() / 2];
    };
    const auto byIdentity = run([&](const auto& route) { return ledger.findIdentity(route.connection_identity).record; });
    const auto unique = run([&](const auto& route) { return ledger.findUnique(route); });
    std::cout << count << " peers: identity " << byIdentity << ", unique " << unique << " ns/op\n";
}
}

int main() {
    std::cout << std::fixed << std::setprecision(2);
    for (int count : {1, 2, 8, 32, 128}) measure(count);
}
