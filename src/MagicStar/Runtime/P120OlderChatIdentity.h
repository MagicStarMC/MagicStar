#pragma once

#include <string>

namespace magicstar {

// Only the two chat claims from this fully authenticated BDS actor. Never
// populate these from a client packet, persist them, or record them in logs.
struct P120OlderChatIdentity {
    std::string name;
    std::string xuid;
};

} // namespace magicstar
