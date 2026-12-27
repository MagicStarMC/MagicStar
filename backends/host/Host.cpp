#include "MagicStar/BackendProfile.h"
#include "MagicStar/Native/BackendAbiValidator.h"
#include "ll/api/io/Logger.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/mod/RegisterHelper.h"

namespace magicstar::host {

class Host {
public:
    static Host& instance() {
        static Host host;
        return host;
    }

    bool load() { return true; }
    bool enable() {
        auto& logger = mod.getLogger();
        if (!native::validateBackendAbi(logger)) return false;
        logger.info("MagicStar host ready protocol={} mode=native", backend::kProtocol);
        return true;
    }
    bool disable() { return true; }
    bool unload() { return true; }
private:
    ll::mod::NativeMod& mod = *ll::mod::NativeMod::current();
};

} // namespace magicstar::host

LL_REGISTER_MOD(magicstar::host::Host, magicstar::host::Host::instance());
