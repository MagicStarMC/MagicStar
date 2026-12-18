#pragma once

#include "MagicStar/PacketAdapters/P121/P121Protocol.h"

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

inline bool ObserveP121Login(int protocol) noexcept {
    static const bool all = DiagnosticRequested("MAGICSTAR_P121_LOGIN_OBSERVATION");
    return (all && packet_adapters::P121ReadinessBit(protocol)) ||
           (packet_adapters::IsP1219xProtocol(protocol) && P1219xLoginObservationEnabled());
}

} // namespace magicstar::native
