#pragma once

#include "MagicStar/Native/ResidentHooks.h"

namespace ll::io {
class Logger;
}

namespace magicstar::native {

class HookManager {
public:
    [[nodiscard]] bool installCore(ll::io::Logger&);
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    [[nodiscard]] bool installLegacyLogin(ll::io::Logger&);
    [[nodiscard]] bool installLegacyWindowsLogin(ll::io::Logger&);
    [[nodiscard]] bool installLegacyWorld(ll::io::Logger&);

    [[nodiscard]] bool legacyWorldInstalled() const noexcept {
        return mHooks.installed(NetworkHook::LegacyLogin) &&
               mHooks.installed(NetworkHook::SingleSend) &&
               mHooks.installed(NetworkHook::Broadcast);
    }
#endif
    [[nodiscard]] bool mayHavePublished() const noexcept { return mHooks.mayHavePublished(); }

private:
    ResidentHooks mHooks;
};

} // namespace magicstar::native
