#pragma once

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>

namespace magicstar::native {

// Accept the same UUID spellings as the Go verifier. Never discard arbitrary
// characters: e.g. a malformed prefix must not alias a different client.
[[nodiscard]] inline std::string normalizeOfflineId(std::string_view value) {
    if (value.size() >= 9) {
        auto prefix = value.substr(0, 9);
        constexpr std::string_view urn = "urn:uuid:";
        std::size_t i = 0;
        while (i < urn.size() && (prefix[i] == urn[i] ||
               (prefix[i] >= 'A' && prefix[i] <= 'Z' && prefix[i] + 32 == urn[i]))) ++i;
        if (i == urn.size()) value.remove_prefix(i);
    }
    if (value.starts_with('{') && value.ends_with('}')) value = value.substr(1, value.size() - 2);
    if (value.size() != 32 && value.size() != 36) return {};
    std::string hex;
    hex.reserve(32);
    for (std::size_t i = 0; i < value.size(); ++i) {
        const char c = value[i];
        if (value.size() == 36 && (i == 8 || i == 13 || i == 18 || i == 23)) {
            if (c != '-') return {};
        } else if (c >= 'A' && c <= 'F') hex.push_back(static_cast<char>(c - 'A' + 'a'));
        else if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')) hex.push_back(c);
        else return {};
    }
    return hex.find_first_not_of('0') == std::string::npos ? std::string{} : hex;
}

[[nodiscard]] inline std::string canonicalOfflineId(std::string_view value) {
    auto hex = normalizeOfflineId(value);
    if (hex.empty()) return {};
    for (auto pos : {20, 16, 12, 8}) hex.insert(pos, 1, '-');
    return hex;
}

[[nodiscard]] inline bool canonicalXuid(std::string_view value) {
    if (value.empty() || value.front() == '0' || value.size() > 20) return false;
    std::uint64_t number{};
    const auto end = value.data() + value.size();
    const auto parsed = std::from_chars(value.data(), end, number);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

} // namespace magicstar::native
