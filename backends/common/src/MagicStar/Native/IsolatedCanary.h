#pragma once

#include <string_view>

#if defined(_WIN32)
#include <Windows.h>
#endif

namespace magicstar::native {

inline bool IsolatedCanaryRequested(const char* variable) noexcept {
#if defined(_WIN32)
    char value[9]{};
    const auto length = GetEnvironmentVariableA(variable, value, static_cast<DWORD>(sizeof(value)));
    if (length != 8 || std::string_view(value, length) != "isolated") return false;
    wchar_t path[32768]{};
    const auto pathLength = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(sizeof(path) / sizeof(*path)));
    if (pathLength < 3 || pathLength >= sizeof(path) / sizeof(*path) || path[1] != L':' || path[2] != L'\\')
        return false;
    const std::wstring_view relative(path + 3, pathLength - 3);
    constexpr std::wstring_view prefix = L"magicstar-latest-runtime-";
    constexpr std::wstring_view suffix = L"\\bedrock_server_mod.exe";
    if (relative.size() != prefix.size() + 12 + suffix.size() ||
        !relative.starts_with(prefix) || !relative.ends_with(suffix)) return false;
    for (const auto digit : relative.substr(prefix.size(), 12)) {
        if (!((digit >= L'0' && digit <= L'9') || (digit >= L'a' && digit <= L'f'))) return false;
    }
    return true;
#else
    static_cast<void>(variable);
    return false;
#endif
}

} // namespace magicstar::native
