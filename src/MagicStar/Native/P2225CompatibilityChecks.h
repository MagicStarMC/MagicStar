#pragma once

namespace ll::mod {
class NativeMod;
}

namespace magicstar::native {

[[nodiscard]] bool validateP2225ToP1001Startup(ll::mod::NativeMod&);
[[nodiscard]] bool validateP2225LoadingEnd(ll::mod::NativeMod&);
[[nodiscard]] bool validateP2225ToP2168Bootstrap(ll::mod::NativeMod&);
[[nodiscard]] bool validateP2225ToP2193Startup(ll::mod::NativeMod&);
[[nodiscard]] bool validateP2225ToP2259Startup();
[[nodiscard]] bool validateP2225ToP975Bootstrap(ll::mod::NativeMod&);
[[nodiscard]] bool validateP2225ToP944Bootstrap(ll::mod::NativeMod&);
[[nodiscard]] bool probeP2225ToP120InitialWorld(ll::mod::NativeMod&, int protocol);
[[nodiscard]] bool validateP2225ToP924Bootstrap(ll::mod::NativeMod&);
[[nodiscard]] unsigned validateP2225ToP121Bootstrap(ll::mod::NativeMod&);

bool probeP2225ToP2168StartGame(ll::mod::NativeMod&);
bool probeP2225ToP2168InitialWorld(ll::mod::NativeMod&);

[[nodiscard]] bool validateP2225BlockRegistry(ll::mod::NativeMod&);

} // namespace magicstar::native
