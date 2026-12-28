#pragma once

#include <Windows.h>
#include <filesystem>

namespace magicstar::host {

// The Go runtime and installed native hooks are resident for the lifetime
// of BDS. Resolve both optional APIs from the same absolute module path.
inline HMODULE companion(const std::filesystem::path& directory) {
    static const HMODULE module = [&]() -> HMODULE {
        const auto path = std::filesystem::absolute(directory / "LegacyLogin.dll");
        if (!std::filesystem::is_regular_file(path)) return nullptr;
        return LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    }();
    return module;
}

} // namespace magicstar::host
