#include "MagicStar/Native/P1219xLoginShape.h"
#include "MagicStar/Native/LegacyLogin.h"
#include "MagicStar/Native/P2259OnlineLogin.h"
#include "MagicStar/Native/OfflineLogin.h"

#include <cstring>
#include <source_location>
#include <stdexcept>
#include <string>

namespace {
using namespace magicstar::packet_adapters;

void require(bool ok, std::source_location line = std::source_location::current()) {
    if (!ok) throw std::runtime_error("legacy Login envelope mismatch at line " + std::to_string(line.line()));
}

std::string member(std::string_view bytes) {
    std::string out;
    for (unsigned shift = 0; shift < 32; shift += 8)
        out.push_back(static_cast<char>(bytes.size() >> shift));
    return out.append(bytes);
}

std::string login(std::string_view outer, std::string_view client) {
    std::string frame("\x01\0\0\x02\x6e", 5);
    auto request = member(outer) + member(client);
    wire::appendVarUInt32(frame, static_cast<std::uint32_t>(request.size()));
    return frame + request;
}

void testLoginChecks2259() {
    using namespace magicstar::native;
    auto frame = login(R"({"AuthenticationType":2,"Token":"example"})", "client");
    SharedWriteLoginProtocolVersion(frame, InspectLoginPrefix(frame, 622), 2259);
    const auto prefix = InspectLoginPrefix(frame, 2259);
    const auto original = frame;
    constexpr auto verified = +[](const char*, std::uint32_t, OfflineIdentityWire* out) {
        *out = OfflineIdentityWire{"10799783341309477835", "Player", "public",
                                   "36f9f589-9a36-35b5-a2db-4c5655c82b1e", "33a01a05-65c7-4d26-8bf4-000000000001"};
        return 4;
    };
    const auto noVerifier = checkLogin(2259, frame, prefix, nullptr, nullptr);
    require(noVerifier.online == 0 && noVerifier.offline == 0 && frame == original);
    auto full = checkLogin(2259, frame, prefix, [](const char* bytes, std::uint32_t size) {
        return static_cast<int>(std::string_view(bytes, size).find(":2") + 2);
    }, verified);
    require(full.online == 1 && full.offline == 0 && full.proof.selfSignedId.empty() && frame.find(":0") != frame.npos);
    frame = original;
    auto offline = checkLogin(2259, frame, prefix, [](const char*, std::uint32_t) { return -32; }, verified);
    require(offline.online == -32 && offline.offline == 4 && offline.proof.identity.name == std::string_view("Player") &&
            offline.proof.selfSignedId == "33a01a05-65c7-4d26-8bf4-000000000001" && frame == original);
    auto skipped = checkLogin(2259, frame, prefix, [](const char*, std::uint32_t) { return 0; }, verified);
    require(skipped.online == 0 && skipped.offline == 4 && frame == original);
    for (int protocol : {589, 671, 685, 800, 818, 819, 860, 898, 924, 944, 975, 1001, 2168, 2193}) {
        const auto layout = LegacyChainEnvelope(protocol);
        const auto outer = layout == ChainEnvelope::Direct ? R"({"chain":["single"]})" :
                           layout == ChainEnvelope::Certificate ? R"({"AuthenticationType":2,"Certificate":"chain","Token":""})" :
                           R"({"AuthenticationType":2,"Certificate":"placeholder","Token":"example"})";
        auto sample = login(outer, "signed.client");
        SharedWriteLoginProtocolVersion(sample, InspectLoginPrefix(sample, 622), protocol);
        const auto p = InspectLoginPrefix(sample, protocol);
        SharedWriteLoginProtocolVersion(sample, p, 2225);
        const auto before = sample;
        require(checkLogin(protocol, sample, p, nullptr, nullptr).offline == 0 && sample == before);
        const auto checked = checkLogin(protocol, sample, p, nullptr, verified);
        require(checked.offline == 4 && login_shape::observe(sample, p).layout == "self_signed");
        require(sample.ends_with(member("signed.client")));
        require((sample != before) == (layout == ChainEnvelope::Direct));
    }
    for (int protocol : {819, 1001, 2225, 9999}) {
        for (auto outer : {R"({"AuthenticationType":0,"Certificate":"c","Token":""})",
                           R"({"AuthenticationType":1,"Token":"t"})", R"({"chain":["single"]})"}) {
            auto sample = login(outer, "client");
            const auto p = InspectLoginPrefix(sample, 622);
            require(checkLogin(protocol, sample, p, nullptr, verified).offline == 0);
        }
    }
    auto& proof = offline.proof;
    require(prepareOfflineLogin(frame, prefix, nullptr, proof) == 0 && proof.selfSignedId.empty());
    require(prepareOfflineLogin(frame, prefix, [](const char*, std::uint32_t, OfflineIdentityWire*) { return -5; }, proof) == -5);
    require(prepareOfflineLogin(frame, prefix, [](const char*, std::uint32_t, OfflineIdentityWire*) { return 1; }, proof) == -1);
    require(prepareOfflineLogin(frame, prefix, [](const char*, std::uint32_t, OfflineIdentityWire*) { return 99; }, proof) == -1);
    require(prepareOfflineLogin(frame, prefix, [](const char*, std::uint32_t, OfflineIdentityWire*) { return 4; }, proof) == -1);
    static std::size_t field;
    for (field = 0; field < 5; ++field) {
        require(prepareOfflineLogin(frame, prefix, [](const char* bytes, std::uint32_t n, OfflineIdentityWire* out) {
            verified(bytes, n, out);
            constexpr std::size_t offsets[]{0, 32, 96, 352, 389, 426};
            std::memset(reinterpret_cast<char*>(out) + offsets[field], 'X', offsets[field + 1] - offsets[field]);
            return 4;
        }, proof) == -1 && proof.selfSignedId.empty());
    }
    for (std::size_t n = 0; n < frame.size(); ++n)
        require(prepareOfflineLogin(std::string_view(frame).substr(0, n), prefix, verified, proof) == 0 &&
                proof.selfSignedId.empty());
}

} // namespace

namespace magicstar::tests {
void runLegacyLoginEnvelopeTests() {
    testLoginChecks2259();
    {
        using magicstar::native::prepareOnlineLogin;
        auto frame = login(R"({"AuthenticationType":2,"Token":"sample2"})", std::string(256, '2'));
        SharedWriteLoginProtocolVersion(frame, InspectLoginPrefix(frame, 622), 2259);
        const auto prefix = InspectLoginPrefix(frame, 2259);
        const auto original = frame;
        require(prepareOnlineLogin(frame, prefix, nullptr) == 0 && frame == original);
        require(prepareOnlineLogin(frame, prefix, [](const char*, std::uint32_t){ return -3; }) == -3 &&
                frame == original);
        require(prepareOnlineLogin(frame, prefix, [](const char*, std::uint32_t n){ return int(n + 1); }) == -1 &&
                frame == original);
        require(prepareOnlineLogin(frame, prefix, [](const char* bytes, std::uint32_t n){
            return static_cast<int>(std::string_view(bytes, n).find('2', 4) + 1);
        }) == 1);
        auto expected = original;
        expected[expected.find(":2") + 1] = '0';
        require(frame == expected);
    }
    using magicstar::native::login_shape::wrapLegacyChain;
    constexpr auto chain = R"({ "chain" : ["sample.1","sample.2"] })";
    using magicstar::native::ChainEnvelope;
    using magicstar::native::LegacyChainEnvelope;
    using magicstar::native::login_shape::certificateRequest;
    for (int other : {687, 711, 713, 728, 730, 801, 820, 898, 2225, 2259})
        require(LegacyChainEnvelope(other) == ChainEnvelope::Native);
    for (int protocol : {671, 685, 686, 712, 729, 748, 766, 776, 786, 800}) {
        require(LegacyChainEnvelope(protocol) == ChainEnvelope::Direct);
        constexpr auto legacy = R"({"chain":["a","b","c"]})";
        auto frame = login(legacy, "signed.client.data");
        frame[3] = static_cast<char>(protocol >> 8);
        frame[4] = static_cast<char>(protocol & 0xff);
        const auto prefix = InspectLoginPrefix(frame, protocol);
        require(prefix.status == LoginFrameStatus::Ready);
        SharedWriteLoginProtocolVersion(frame, prefix, 2225);
        require(wrapLegacyChain(frame, prefix));
        const auto native = InspectLoginPrefix(frame, 2225);
        require(native.status == LoginFrameStatus::Ready);
        require(magicstar::native::login_shape::observe(frame, native).shape == "certificate_empty_token");
        require(frame.ends_with(member("signed.client.data")));
        const auto copy = frame;
        require(certificateRequest(frame, native) == member(legacy) + member("signed.client.data"));
        require(!wrapLegacyChain(frame, native) && frame == copy);
    }
    for (int protocol : {818, 819, 827, 844, 859, 860})
        require(LegacyChainEnvelope(protocol) == ChainEnvelope::Certificate);
    for (auto outer : {R"({"Certificate":"x","AuthenticationType":0,"Token":"present"})",
                       R"({"Certificate":"x","AuthenticationType":2,"Token":""})",
                       R"({"Certificate":"x","AuthenticationType":0,"Token":"","Token":""})",
                       R"({"Certificate":"x","AuthenticationType":0})"}) {
        auto frame = login(outer, "signed.client.data");
        require(certificateRequest(frame, InspectLoginPrefix(frame, 622)).empty());
    }
    for (int size : {1, 70, 127, 128, 16383, 16384, 250000}) {
        const auto client = std::string(size, 'Z') + std::string("\0end", 4);
        auto frame = login(chain, client);
        const auto prefix = InspectLoginPrefix(frame, 622);
        require(prefix.status == LoginFrameStatus::Ready);
        SharedWriteLoginProtocolVersion(frame, prefix, 2225);
        require(wrapLegacyChain(frame, prefix));
        require(InspectLoginPrefix(frame, 2225).status == LoginFrameStatus::Ready);
        std::size_t offset = 5;
        const auto total = wire::readVarUInt<std::uint32_t>(frame, offset);
        require(total && *total == frame.size() - offset);
        const auto length = wire::little32(frame.substr(offset, 4));
        const auto outer = nlohmann::json::parse(frame.substr(offset + 4, length));
        require(outer.at("Certificate") == chain && outer.at("AuthenticationType") == 0 && outer.at("Token") == "");
        require(frame.substr(offset + 4 + length) == member(client));
        const auto copy = frame;
        require(!wrapLegacyChain(frame, prefix) && frame == copy);
    }
    for (auto bad : {R"({"chain":[]})", R"({"chain":["x"],"chain":["y"]})",
                     R"({"chain":["x"],"Token":"sample"})", R"({"chain":[1]})", "{"}) {
        auto frame = login(bad, "client");
        const auto copy = frame;
        require(!wrapLegacyChain(frame, InspectLoginPrefix(frame, 622)) && frame == copy);
    }
    auto frame = login(chain, std::string(1024 * 1024 - 70, 'x'));
    const auto copy = frame;
    const auto prefix = InspectLoginPrefix(frame, 622);
    require(prefix.status == LoginFrameStatus::Ready && !wrapLegacyChain(frame, prefix) && frame == copy);
}
} // namespace magicstar::tests
