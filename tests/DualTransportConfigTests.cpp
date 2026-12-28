#include "MagicStar/Native/RuntimeConfig.h"

#include <iostream>
#include <string_view>

namespace {
struct Log {
    int warnings = 0;
    void info(const char*) {}
    void warn(const char*, auto&&...) { ++warnings; }
};

void require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}
}

int main(int argc, char** argv) {
    using namespace magicstar::native;
    if (argc != 2) throw std::invalid_argument("pass a fresh scratch directory");
    const std::filesystem::path root(argv[1]);
    require(std::filesystem::create_directory(root), "refusing to overwrite an existing directory");
    Log log;
    const auto defaults = root / "default.json";
#if MAGICSTAR_MANAGED_RAKNET_LAB
    constexpr bool autoEnable = true;
#else
    constexpr bool autoEnable = false;
#endif
    require(loadRuntimeConfig(defaults, log).dualTransportRequested == autoEnable && log.warnings == 0, "defaults");
    const auto saved = nlohmann::json::parse(std::ifstream(defaults));
    require(saved.at("dualTransport").at("enabled") == autoEnable, "generated default must match this build");
    require(loadRuntimeConfig(defaults, log).dualTransportRequested == autoEnable, "reload first-run settings");

    const auto check = [&](std::string_view name, std::string_view field, bool requested, int warnings) {
        const auto path = root / name;
        std::ofstream(path) << R"({"compatibility":{"disabledProtocols":[898]},"translationCacheMiB":12)"
                            << field << "}";
        Log observed;
        const auto config = loadRuntimeConfig(path, observed);
        require(config.dualTransportRequested == requested && observed.warnings == warnings,
                "invalid dualTransport request or warning");
        require(config.cacheMiB == 12 && !config.compatibility.allows(898) &&
                config.compatibility.allows(2193) && config.compatibility.allows(2259),
                "dualTransport must not change adapter or cache policy");
    };
    check("legacy.json", "", false, 0);
    check("on.json", R"(,"dualTransport":{"enabled":true})", true, 0);
    check("off.json", R"(,"dualTransport":{"enabled":false})", false, 0);
    check("string.json", R"(,"dualTransport":{"enabled":"true"})", false, 1);
    check("null.json", R"(,"dualTransport":null)", false, 1);
    check("empty.json", R"(,"dualTransport":{})", false, 1);
    check("extra.json", R"(,"dualTransport":{"enabled":true,"port":19133})", false, 1);
    std::cout << "8 dual transport configuration cases passed\n";
}
