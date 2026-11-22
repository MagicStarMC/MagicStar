#pragma once

#include <string>

namespace magicstar {

struct SessionIdentity {
    std::string ownerKey;
    std::string connectionToken;

    bool operator==(const SessionIdentity&) const = default;
};

} // namespace magicstar
