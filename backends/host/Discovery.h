#pragma once

namespace ll::mod { class NativeMod; }
namespace magicstar::host {

bool startDiscovery(ll::mod::NativeMod& mod, unsigned short joinPort);
void stopDiscovery();

} // namespace magicstar::host
