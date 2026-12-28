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
    std::uint64_t player{};
    std::vector<std::uint32_t> acknowledged{};
};

// One object per native connection. No LL types, native pointers or borrowed frame
// buffers survive the call. The host commits a publication only after send returns.
class Session {
public:
    Session(Route selected, std::shared_ptr<const Definitions> world, Digest sha256,
            TranslationCache* sharedCache = nullptr)
        : route(selected), definitions(std::move(world)), digest(sha256), blocks(selected), cache(sharedCache) {}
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
    TranslationCache* cache;
    Window window;
    RequestLedger requests;
    std::uint64_t player{};
    std::string deferredWorld;
    std::vector<std::string> actorProperties;
    std::size_t deferredBytes{};
    Phase phase = Phase::Settings;
    std::mutex mutex;
    std::shared_ptr<const ItemTable> items;
    std::shared_ptr<const Directory> recipes;
    std::shared_ptr<const Directory> creative;
    std::shared_ptr<const packet_adapters::LegacyAimCatalog> aim;
};

} // namespace magicstar::translation
