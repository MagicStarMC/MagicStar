#pragma once

#include "MagicStar/Translation/Catalog.h"
#include "MagicStar/Translation/Bootstrap.h"
#include "MagicStar/Translation/RequestLedger.h"
#include "MagicStar/Translation/World.h"
#include "MagicStar/Translation/Terrain.h"

#include <memory>
#include <mutex>
#include <vector>

namespace magicstar::translation {

struct Publication {
    Delivery packet;
    std::vector<std::string> before{};
    std::shared_ptr<const ItemTable> items{};
    std::optional<Window> window{};
    std::shared_ptr<const Directory> directory{};
    std::shared_ptr<const packet_adapters::LegacyAimCatalog> aim{};
    AnnouncedPlayer player{};
    std::vector<std::uint32_t> acknowledged{};

    // Stateless sends never write back to the connection. Only these
    // transitions and prepared values need the post-send ownership check.
    [[nodiscard]] bool needsCommit(std::uint32_t id) const noexcept {
        return id == 143 || id == 11 || id == 162 || player.runtime || items || window || directory || aim ||
               !acknowledged.empty();
    }
};

// One object per native connection. No LL types, native pointers or borrowed frame
// buffers survive the call. The host commits a publication only after send returns.
class Session {
public:
    Session(Route selected, std::shared_ptr<const Definitions> world, Digest sha256,
            std::shared_ptr<TranslationCache> sharedCache = {})
        : route(selected), definitions(std::move(world)), digest(sha256), blocks(selected), cache(std::move(sharedCache)) {}
    // The 26.60 native admission path owns settings, signed Login and transport selection.
    static std::shared_ptr<Session> afterLogin(Route selected, std::shared_ptr<const Definitions> world,
                                               Digest sha256, std::shared_ptr<TranslationCache> sharedCache) {
        auto session = std::make_shared<Session>(selected, std::move(world), sha256, std::move(sharedCache));
        session->phase = Phase::Joining;
        return session;
    }
    const Route route;

    Action receive(std::string& bytes);
    Publication prepare(Frame frame);
    void sent(std::uint32_t id, Publication& publication);
    bool fail();

private:
    enum class Phase { Settings, Login, Joining, World, Playing, Failed };
    const std::shared_ptr<const Definitions> definitions;
    Digest digest;
    BlockMap blocks;
    std::shared_ptr<TranslationCache> cache;
    Window window;
    RequestLedger requests;
    AnnouncedPlayer player{};
    std::string deferredWorld;
    std::vector<std::string> actorProperties;
    std::vector<std::string> earlyInventory;
    std::size_t deferredBytes{};
    Phase phase = Phase::Settings;
    std::mutex mutex;
    std::shared_ptr<const ItemTable> items;
    std::shared_ptr<const Directory> recipes;
    std::shared_ptr<const Directory> creative;
    std::shared_ptr<const packet_adapters::LegacyAimCatalog> aim;
};

} // namespace magicstar::translation
