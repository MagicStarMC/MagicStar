#pragma once

#include "MagicStar/Registries/BlockMap.h"
#include "MagicStar/Runtime/TranslationCache.h"

namespace magicstar::translation {

Action chunkRequest(Route route, std::string& bytes);
Delivery terrain(Route route, Frame frame, const BlockMap& blocks, TranslationCache* cache);

} // namespace magicstar::translation
