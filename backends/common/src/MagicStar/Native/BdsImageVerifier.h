#pragma once

namespace ll::io {
class Logger;
}

namespace magicstar::native {

[[nodiscard]] bool verifyBdsImage(ll::io::Logger&);

} // namespace magicstar::native
