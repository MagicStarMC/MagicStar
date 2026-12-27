#include "MagicStar/Native/P1219xLoginShape.h"
#include "MagicStar/Native/LegacyLogin.h"

#include <stdexcept>
#include <string>

namespace {
using namespace magicstar::packet_adapters;

void require(bool ok) {
    if (!ok) throw std::runtime_error("legacy Login envelope mismatch");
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
} // namespace

int main() {
    using magicstar::native::login_shape::wrapLegacyChain;
    constexpr auto chain = R"({ "chain" : ["sample.1","sample.2"] })";
    using magicstar::native::ChainEnvelope;
    using magicstar::native::LegacyChainEnvelope;
    using magicstar::native::login_shape::certificateRequest;
    for (int other : {671, 687, 711, 713, 728, 730, 801, 820, 898, 2225})
        require(LegacyChainEnvelope(other) == ChainEnvelope::Native);
    for (int protocol : {685, 686, 712, 729, 748, 766, 776, 786, 800}) {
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
