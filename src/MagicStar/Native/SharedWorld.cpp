#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/VanillaDefinitions.h"
#include "MagicStar/Translation/Session.h"

#include "ll/api/mod/NativeMod.h"

namespace magicstar {
using namespace translation;

bool MagicStar::loadSharedDefinitions() {
    mWorldDefinitions = native::loadDefinitions(getSelf().getConfigDir(), getSelf().getModDir());
    if (!mWorldDefinitions) {
        getSelf().getLogger().error("MagicStar missing or mismatched vanilla world or item definitions");
        return false;
    }
    if (mWorldDefinitions->items.empty())
        getSelf().getLogger().warn("MagicStar legacy-item-components.bin missing, no separate item components for protocols 685-766");
    getSelf().getLogger().info("MagicStar shared world enabled host={}", ProtocolRegistry::kCanonicalProtocol);
    return true;
}

std::shared_ptr<Session> MagicStar::prepareSharedWorld(int protocol) {
    const Route route{ProtocolRegistry::kCanonicalProtocol, protocol};
    // 2259 keeps its dedicated NetherNet presentation and native offhand operations.
    if (!route.known() || route.native() || protocol == 2259) return {};
    return Session::afterLogin(route, mWorldDefinitions, native::Sha256Lowercase, mTranslationCache);
}

} // namespace magicstar
