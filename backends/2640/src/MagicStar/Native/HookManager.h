#pragma once

#include "MagicStar/Native/ResidentHooks.h"

namespace ll::io {
class Logger;
}

namespace magicstar::native {

class HookManager {
public:
    [[nodiscard]] bool installCore(ll::io::Logger&);
    [[nodiscard]] bool installP2168BusinessSends(ll::io::Logger&);
    [[nodiscard]] bool mayHavePublished() const noexcept { return mHooks.mayHavePublished(); }

private:
    ResidentHooks mHooks;
};

} // namespace magicstar::native
