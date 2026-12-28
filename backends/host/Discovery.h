#pragma once

namespace ll::mod { class NativeMod; }
namespace magicstar::native { struct RuntimeConfig; }
namespace magicstar::host {

bool startDiscovery(ll::mod::NativeMod& mod, const native::RuntimeConfig& options);
void stopDiscovery();

} // namespace magicstar::host
