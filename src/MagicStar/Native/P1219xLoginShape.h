#pragma once

#include "MagicStar/PacketAdapters/Common/LoginFrame.h"
#include "nlohmann/json.hpp"

namespace magicstar::native::login_shape {

// A single-use, non-DOM observer. Only the known outer keys and their types
// matter. The parser owns its temporary strings; never retain or print them.
struct Observation {
    std::string_view shape = "unobserved";
    std::string_view layout = "unknown";
};

class Envelope final : public nlohmann::json_sax<nlohmann::json> {
    enum Field : unsigned { Chain = 1, Mode = 2, Certificate = 4, Token = 8 };
    unsigned seen = 0, current = 0;
    bool root = false, array = false, hasChainEntry = false, hasToken = false, hasCertificate = false;
    std::string_view layout = "unknown";

public:
    bool start_object(std::size_t) override {
        if (root) return false;
        root = true;
        return true;
    }
    bool key(string_t& name) override {
        if (name == "chain") current = Chain;
        else if (name == "AuthenticationType") current = Mode;
        else if (name == "Certificate") current = Certificate;
        else if (name == "Token") current = Token;
        else return false;
        if (seen & current) return false;
        seen |= current;
        return true;
    }
    bool end_object() override { return true; }
    bool start_array(std::size_t) override {
        if (array || current != Chain) return false;
        array = true;
        return true;
    }
    bool end_array() override {
        array = false;
        return hasChainEntry;
    }
    bool string(string_t& value) override {
        if (array) {
            if (value.empty()) return false;
            hasChainEntry = true;
            return true;
        }
        if (current == Token) {
            hasToken = !value.empty();
            return true;
        }
        if (current != Certificate) return false;
        hasCertificate = !value.empty();
        return true;
    }
    bool number_integer(number_integer_t value) override {
        return value >= 0 && number_unsigned(static_cast<number_unsigned_t>(value));
    }
    bool number_unsigned(number_unsigned_t value) override {
        if (current != Mode) return false;
        // Wire discriminators, not an authentication verdict or an account state.
        switch (value) {
        case 0: layout = "full"; break;
        case 1: layout = "guest"; break;
        case 2: layout = "self_signed"; break;
        default: return false;
        }
        return true;
    }
    bool null() override { return false; }
    bool boolean(bool) override { return false; }
    bool number_float(number_float_t, const string_t&) override { return false; }
    bool binary(binary_t&) override { return false; }
    bool parse_error(std::size_t, const std::string&, const nlohmann::detail::exception&) override {
        return false;
    }

    [[nodiscard]] Observation result() const noexcept {
        if (seen == Chain && hasChainEntry) return {"chain_only", "legacy"};
        if (seen == (Mode | Certificate) && hasCertificate) return {"certificate_no_token_field", layout};
        if (seen == (Mode | Certificate | Token) && hasCertificate)
            return {hasToken ? "certificate_with_token" : "certificate_empty_token", layout};
        if ((seen == (Mode | Token) || seen == (Mode | Certificate | Token)) && hasToken)
            return {"token_only", layout};
        return {"other"};
    }
};

// Called outside the ingress lock. On some protocols the normal path
// validates only the outer span, so check both member lengths here.
// The version edit does not move the request. Never parse ClientData or any
// signed value. A diagnostic failure cannot reject or modify a Login.
[[nodiscard]] inline Observation observe(std::string_view frame,
                                         packet_adapters::LoginPrefix prefix) noexcept {
    try {
        if (prefix.status != packet_adapters::LoginFrameStatus::Ready ||
            prefix.protocol_offset > frame.size() || frame.size() - prefix.protocol_offset < 4)
            return {};
        const auto body = frame.substr(prefix.protocol_offset + 4);
        packet_adapters::detail::PacketCursor cursor(body);
        const auto size = cursor.var32();
        if (!cursor.valid() || size != body.size() - cursor.offset()) return {};
        const auto length = cursor.little32();
        if (!length || length > 64 * 1024) return {};
        const auto outer = cursor.readBytes(length);
        const auto clientLength = cursor.little32();
        if (!clientLength) return {};
        cursor.skip(clientLength);
        if (!cursor.finished()) return {};
        if (outer.find('\0') != std::string_view::npos) return {"other"};
        Envelope shape;
        return nlohmann::json::sax_parse(outer, &shape) ? shape.result() : Observation{"other"};
    } catch (...) {
        return {};
    }
}

// Only the verifier needs the old framing. Keep the original wrapped request
// for BDS and leave every token-bearing request on its native authentication path.
[[nodiscard]] inline std::string certificateRequest(std::string_view frame, packet_adapters::LoginPrefix prefix) {
    const auto shape = observe(frame, prefix);
    if (shape.shape != "certificate_empty_token" || shape.layout != "full") return {};
    const auto body = frame.substr(prefix.protocol_offset + 4);
    packet_adapters::detail::PacketCursor cursor(body);
    (void)cursor.var32();
    const auto length = cursor.little32();
    const auto outer = nlohmann::json::parse(cursor.readBytes(length));
    const auto& chain = outer.at("Certificate").get_ref<const std::string&>();
    if (chain.empty() || chain.find('\0') != std::string::npos) return {};
    std::string request;
    for (unsigned shift = 0; shift < 32; shift += 8)
        request.push_back(static_cast<char>(chain.size() >> shift));
    request.append(chain);
    request.append(body.substr(cursor.offset()));
    return request;
}

enum class ChainAuthentication { Full = 0, SelfSigned = 2 };

// Preserve both signed payloads. Only a verified single-entry chain can select SelfSigned.
[[nodiscard]] inline bool wrapLegacyChain(std::string& frame, packet_adapters::LoginPrefix prefix,
                                          ChainAuthentication auth = ChainAuthentication::Full) {
    if (observe(frame, prefix).shape != "chain_only") return false;
    const auto versionEnd = prefix.protocol_offset + 4;
    const auto body = std::string_view(frame).substr(versionEnd);
    packet_adapters::detail::PacketCursor cursor(body);
    (void)cursor.var32();
    const auto length = cursor.little32();
    const auto chain = cursor.readBytes(length);
    const auto client = body.substr(cursor.offset());
    const auto outer = nlohmann::json{
        {"Certificate", std::string(chain)}, {"AuthenticationType", static_cast<int>(auth)}, {"Token", ""}
    }.dump();
    std::string converted(frame, 0, versionEnd);
    const auto size = 4 + outer.size() + client.size();
    packet_adapters::wire::appendVarUInt32(converted, static_cast<std::uint32_t>(size));
    if (converted.size() + size > 1024U * 1024U) return false;
    for (unsigned shift = 0; shift < 32; shift += 8)
        converted.push_back(static_cast<char>(outer.size() >> shift));
    converted.append(outer);
    converted.append(client);
    frame.swap(converted);
    return true;
}

} // namespace magicstar::native::login_shape
