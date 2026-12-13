#pragma once

#include "MagicStar/Runtime/SessionIdentity.h"

#include <memory>

class NetworkIdentifier;

namespace magicstar::native {

using ::magicstar::SessionIdentity;

SessionIdentity sessionIdentity(NetworkIdentifier const& source);

} // namespace magicstar::native
