#pragma once

#include <string>

namespace magicstar {

// Short-lived display identifiers from this authenticated client's native
// roster. Never populate this from a client chat packet or log its contents.
struct P671ChatIdentity {
    std::string name;
    std::string xuid;
};

} // namespace magicstar
