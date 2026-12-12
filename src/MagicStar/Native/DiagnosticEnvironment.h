#pragma once

#include <string_view>

#if defined(_WIN32)
#include <Windows.h>
#endif

namespace magicstar::native {

inline bool DiagnosticRequested(const char* variable) noexcept {
#if defined(_WIN32)
    char value[9]{};
    const auto length = GetEnvironmentVariableA(variable, value, static_cast<DWORD>(sizeof(value)));
    return length == 8 && std::string_view(value, length) == "isolated";
#else
    static_cast<void>(variable);
    return false;
#endif
}

inline bool P1219xLoginObservationEnabled() noexcept {
    static const bool enabled = DiagnosticRequested("MAGICSTAR_P1219X_LOGIN_OBSERVATION");
    return enabled;
}

} // namespace magicstar::native
