#pragma once

#include <cstdint>

namespace ll::io {
class Logger;
}

namespace magicstar::native {

[[nodiscard]] bool validateBackendAbi(ll::io::Logger&);
[[nodiscard]] std::uintptr_t resolveRequestSettingsDispatcher(ll::io::Logger&);

} // namespace magicstar::native
