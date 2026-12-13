// Compile with the 2632 include path: packet adapters are profile-specific.
// clang++ -std=c++20 -O1 -Ibackends/2632/src -Ibackends/common/src backends/tests/legacy_session.cpp -o legacy_session.exe
// Run: legacy_session.exe [local 2632 config directory]. The default is backends/2632/runtime/config.
// No LeviLamina, server runtime, credentials, or network required.
// The synthetic wire oracles below test conversion and state transitions, NOT a signed client join.
#include "LegacySessionChecks.h"
#include "MagicStar/Runtime/P1001BackendSession.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace std::string_view_literals;
using namespace magicstar;
using namespace magicstar::packet_adapters;
using namespace magicstar::packet_adapters::p1001_backend;
using Status = P1001BackendDispatchStatus;
using Phase = P1001BackendPhase;

// Reference-only StartGame and ItemRegistry, serialized by an independent protocol-1001
// codec. Runtime ID 4242, synthetic checksum, three rule types, five nonsequential item
// IDs (including negatives) and one source-only item. No native login data.
constexpr std::string_view kStartBody =
    "\xa1\x01\x92\x21\x00\x00\x00\x90\x40\x00\x00\x70\xc1\x00\x00\xd0\x40\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x81\x02\x55\x82\x04\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x03\x0f\x64"
    "\x6f\x44\x61\x79\x6c\x69\x67\x68\x74\x43\x79\x63\x6c\x65\x00\x01\x01\x0f\x72\x61\x6e\x64\x6f\x6d"
    "\x54\x69\x63\x6b\x53\x70\x65\x65\x64\x01\x02\x01\x0e\x72\x65\x66\x65\x72\x65\x6e\x63\x65\x46\x6c"
    "\x6f\x61\x74\x00\x03\x00\x00\xa0\x3f\x00\x00\x00\x00\x00\x00\x00\x06\x06\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x01\x2a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x00\x00\x00"
    "\x04\x01\x00\x09\x72\x65\x66\x65\x72\x65\x6e\x63\x65\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x01\x07\x31\x2e\x32\x36\x2e\x33\x32\x0a\x00\x03\x09\x72\x65\x66\x65\x72\x65\x6e"
    "\x63\x65\x3d\x00\x01\x47\x50\x2a\x1f\xb1\x4d\x4e\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x01\x01\x00\x01\x00\x00\x00\x06\x73\x65\x72\x76\x65\x72\x08\x73\x63\x65\x6e"
    "\x61\x72\x69\x6f\x05\x77\x6f\x72\x6c\x64\x05\x6f\x77\x6e\x65\x72"sv;
constexpr std::string_view kItemBody =
    "\x05\x0f\x6d\x69\x6e\x65\x63\x72\x61\x66\x74\x3a\x61\x70\x70\x6c\x65\x00\x20\x01\x02\x0a\x00\x08"
    "\x05\x6c\x61\x62\x65\x6c\x06\x73\x6f\x75\x72\x63\x65\x00\x1a\x6d\x69\x6e\x65\x63\x72\x61\x66\x74"
    "\x3a\x69\x74\x65\x6d\x2e\x77\x6f\x6f\x64\x65\x6e\x5f\x64\x6f\x6f\x72\x40\x00\x00\x00\x0a\x00\x00"
    "\x0f\x6d\x69\x6e\x65\x63\x72\x61\x66\x74\x3a\x73\x74\x69\x63\x6b\x7f\x00\x00\x00\x0a\x00\x00\x0d"
    "\x6d\x69\x6e\x65\x63\x72\x61\x66\x74\x3a\x61\x69\x72\x00\xfe\x00\x00\x0a\x00\x00\x0f\x6d\x69\x6e"
    "\x65\x63\x72\x61\x66\x74\x3a\x73\x74\x6f\x6e\x65\x00\x83\x00\x00\x0a\x00\x00"sv;
constexpr std::string_view kClientItemsDigest =
    "43a9ef888f7d13911c9203daf5a533000cdb62602a2886d54ffc2e4bea70e71b";

std::string readAsset(const std::filesystem::path& folder, const char* name, std::streamsize size) {
    const auto path = folder / name;
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("Missing native reference asset: " + path.string() +
                                        ". Pass the local 2632 config directory as the first argument.");
    if (input.tellg() != size) throw std::runtime_error("Wrong asset size: " + path.string());
    input.seekg(0);
    std::string source(static_cast<std::size_t>(size), '\0');
    if (!input.read(source.data(), size)) throw std::runtime_error("Incomplete asset: " + path.string());
    return source;
}

std::string digest(std::string_view data) {
    return sha256Hex(std::span(reinterpret_cast<const std::uint8_t*>(data.data()), data.size()));
}

void disconnect() {
    P1001BackendSession session(1);
    std::optional<P1001BackendDeliveryToken> token;
    CHECK(session.prepareNativeControl(1, kDisconnect, "\x9c\x02\x01"sv, token) == Status::Malformed); // 142
    CHECK(session.prepareNativeControl(1, kDisconnect, "\0\0"sv, token) == Status::Malformed);
    CHECK(session.prepareNativeControl(1, kDisconnect, "\x9a\x02\x01"sv, token) == Status::Converted); // 141
    CHECK(token && session.cancelEgress(*token));
    CHECK(session.phase() == Phase::Settings);
    CHECK(session.prepareNativeControl(1, kDisconnect, "\0\0\3bye\0"sv, token) == Status::Converted);
    CHECK(token && session.confirmEgress(*token));
    CHECK(session.phase() == Phase::Closed);
    CHECK(!session.confirmSettingsDelivered(1));
}

void emptyOffer() {
    constexpr auto complete = "\3\31resourcepackstackfinished"sv;
    for (bool required : {false, true}) {
        P1001BackendSession session(22);
        std::string info(23, '\0');
        info.front() = static_cast<char>(required);
        P1001BackendDelivery delivery;
        std::string output;
        CHECK(session.confirmSettingsDelivered(22) && session.forwardLogin(22));
        CHECK(session.observeNativeLoginSuccess(22));
        const auto prepare = [&] {
            return session.prepareEgress(22, kPackInfo, info, P1001ReferenceWorldAssets{},
                [](std::uint32_t) -> std::optional<std::uint32_t> { return std::nullopt; }, delivery);
        };
        CHECK(prepare() == Status::Converted);
        CHECK(session.forwardIngress(22, kPackResponse, complete, output) == Status::Rejected);
        CHECK(delivery.confirmation && session.cancelEgress(*delivery.confirmation));
        CHECK(session.forwardIngress(22, kPackResponse, complete, output) == Status::Rejected);
        CHECK(prepare() == Status::Converted);
        CHECK(delivery.confirmation && session.confirmEgress(*delivery.confirmation));
        const auto result = session.forwardIngress(22, kPackResponse, complete, output);
        if (required) {
            CHECK(result == Status::Rejected && session.phase() == Phase::PackResponse);
        } else {
            CHECK(result == Status::Converted && session.phase() == Phase::World);
            CHECK(output == "\4\0\0"sv);
            CHECK(session.forwardIngress(22, kPackResponse, complete, output) == Status::Rejected);
            CHECK(!session.terrainReady(22));
        }
    }
}

void reverseSession(const std::filesystem::path& folder) {
    const auto definitions = readAsset(folder, "p1001-start-game.definitions", 72860);
    const auto client_items = readAsset(folder, "p1001-client-items.bin", 113566);
    const auto client_actors = readAsset(folder, "p1001-client-actors.bin", 8971);
    CHECK(digest(client_items) == kClientItemsDigest);
    CHECK(digest(client_actors) == packet_adapters::detail::kP1001ActorIdentifiersClientSha256);
    P1001ReferenceWorldAssets assets{0x4e4db11f2a504701ULL, definitions, client_items,
                                     {kClientItemsDigest}, nullptr, client_actors};
    P1001BackendSession session(42);
    P1001BackendDelivery delivery;
    std::string ingress;
    auto prepare = [&](std::uint32_t id, std::string_view body) {
        return session.prepareEgress(42, id, body, assets,
            [](std::uint32_t) -> std::optional<std::uint32_t> { return std::nullopt; }, delivery);
    };
    auto confirm = [&] {
        CHECK(delivery.confirmation && session.confirmEgress(*delivery.confirmation));
        CHECK(!session.confirmEgress(*delivery.confirmation));
    };
    constexpr auto ping = "\xff\xee\xdd\xcc\xbb\xaa\x99\x88\x01"sv;
    CHECK(!session.mayPrepareEgress(42, kNetworkStackLatency));
    CHECK(session.forwardIngress(42, kNetworkStackLatency, ping, ingress) == Status::Rejected);
    CHECK(session.confirmSettingsDelivered(42));
    CHECK(session.forwardLogin(42));
    CHECK(!session.mayPrepareEgress(42, kPackInfo));
    CHECK(session.observeNativeLoginSuccess(42));
    CHECK(prepare(kPackInfo, std::string(23, '\0')) == Status::Converted);
    CHECK(delivery.body == std::string(22, '\0'));
    confirm();
    CHECK(session.forwardIngress(42, kPackResponse, "\2\23downloadingfinished"sv, ingress) == Status::Converted);
    CHECK(ingress == "\3\0\0"sv);
    CHECK(prepare(kPackStack, std::string(9, '\0')) == Status::Converted);
    confirm();
    CHECK(session.forwardIngress(42, kPackResponse, "\3\31resourcepackstackfinished"sv, ingress) == Status::Converted);
    CHECK(ingress == "\4\0\0"sv);
    CHECK(session.phase() == Phase::World);
    CHECK(!session.mayPrepareEgress(7, kNetworkStackLatency));
    CHECK(session.mayPrepareEgress(42, kNetworkStackLatency));
    CHECK(!session.mayPrepareEgress(42, 0x3ff));
    CHECK(prepare(kNetworkStackLatency, ping) == Status::Converted);
    CHECK(delivery.body == ping && !delivery.confirmation);
    std::string frame = std::string(1, static_cast<char>(kNetworkStackLatency)) + std::string(ping);
    frame.back() = 0;
    const auto copy = frame;
    CHECK(session.forwardPrimaryIngressFrame(42, frame, frame, nullptr, [] { return true; }) == Status::Converted);
    CHECK(frame == copy);
    for (auto bad : {ping.substr(0, 8), "1234567890"sv, "12345678\2"sv}) {
        CHECK(prepare(kNetworkStackLatency, bad) == Status::Malformed);
        CHECK(session.forwardIngress(42, kNetworkStackLatency, bad, ingress) == Status::Malformed);
    }

    CHECK(!session.mayPrepareEgress(42, kPlayStatus));
    assets.source_start_game_checksum++;
    CHECK(prepare(kStartGame, kStartBody) == Status::Unsupported);
    assets.source_start_game_checksum--;
    CHECK(prepare(kStartGame, kStartBody) == Status::Converted);
    CHECK(digest(delivery.body) == "b841887168d8efb35f7226307d70417d26627ca86e1b5cc6eaf36f6fe3a4c367");
    confirm();
    CHECK(!session.terrainReady(42));
    assets.registry_pins = {"0000000000000000000000000000000000000000000000000000000000000000"};
    CHECK(prepare(kItemRegistry, kItemBody) == Status::Unsupported);
    assets.registry_pins = {kClientItemsDigest};
    CHECK(prepare(kItemRegistry, kItemBody.substr(0, kItemBody.size() - 1)) == Status::Malformed);
    CHECK(prepare(kItemRegistry, kItemBody) == Status::Converted);
    CHECK(digest(delivery.body) == "407af713a39829034a3a2d61f59f3ced96eb9e220246df5430283f5eceb6a71e");
    CHECK(!session.registryBinding(42));
    CHECK(delivery.confirmation && session.cancelEgress(*delivery.confirmation));
    CHECK(!session.terrainReady(42));
    CHECK(prepare(kItemRegistry, kItemBody) == Status::Converted);
    confirm();
    const auto binding = session.registryBinding(42);
    CHECK(session.terrainReady(42) && binding);
    CHECK(binding->FindBackendItemId("minecraft:stone") == -32000);
    CHECK(binding->FindBackendItemId("minecraft:apple") == 8192);
    CHECK(!binding->ToClientItemId(64));
    for (int id : {-32000, -512, 0, 127, 8192}) {
        const auto client = binding->ToClientItemId(id);
        CHECK(client && binding->ToBackendItemId(*client) == id);
    }
    CHECK(prepare(kPlayStatus, "\0\0\0\3"sv) == Status::Converted);
    confirm();
    CHECK(session.forwardIngress(42, kSetLocalPlayerAsInitialized, "\x01"sv, ingress) == Status::Rejected);
    CHECK(session.forwardIngress(42, kSetLocalPlayerAsInitialized, "\x92\x21"sv, ingress) == Status::Converted);
    CHECK(session.nativePlayerRuntimeId(42) == 4242);
    CHECK(!session.observeNativePlayerInitialized(42, 4243));
    CHECK(session.observeNativePlayerInitialized(42, 4242));
    CHECK(session.close(42));
    CHECK(!session.terrainReady(42));
    CHECK(!session.mayPrepareEgress(42, kNetworkStackLatency));
    CHECK(session.forwardIngress(42, kNetworkStackLatency, ping, ingress) == Status::Rejected);
}
} // namespace

int main(int argc, char** argv) try {
    static_assert(backend::kProtocol == 1001);
    if (argc > 2) throw std::runtime_error("Usage: legacy_session.exe [local 2632 config directory]");
    sessionMap();
    disconnect();
    emptyOffer();
    reverseSession(argc == 2 ? argv[1] : "backends/2632/runtime/config");
    std::cout << "OK: SessionMap profile " << backend::kProtocol
              << "; synthetic 1001 -> 2225 packs, world, item binding, spawn, latency, disconnect\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
