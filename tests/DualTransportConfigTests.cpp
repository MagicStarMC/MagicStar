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
    require(saved.at("configVersion") == 2 && readCompatibility(saved).allows(589), "new install");
    require(saved.at("legacySelfSigned") == false, "legacy offline access must be opt-in");
    const auto option = root / "legacy.json";
    std::ofstream(option) << R"({"legacySelfSigned":true})";
    require(loadRuntimeConfig(option, log).legacySelfSigned, "legacy self-signed opt-in ignored");
    Log invalid;
    std::ofstream(option) << R"({"legacySelfSigned":"true"})";
    require(!loadRuntimeConfig(option, invalid).legacySelfSigned && invalid.warnings == 1, "option must be boolean");
    const auto old = root / "native.json";
    const auto nativeOnly = R"({"compatibility":{"1.21":false,"1.26":false}})";
    std::ofstream(old) << nativeOnly;
    const auto policy = loadRuntimeConfig(old, log).compatibility;
    require(!policy.allows(589) && !policy.allows(685) && !policy.allows(2259), "native-only upgrade");
    std::string unchanged;
    std::getline(std::ifstream(old), unchanged);
    require(unchanged == nativeOnly, "upgrade must preserve operator configuration");
    require(!loadRuntimeConfig(old, log).compatibility.allows(671), "second restart reopened old clients");
    require(readCompatibility(nlohmann::json::parse(R"({"compatibility":{"1.21":false}})")).allows(589),
            "one disabled group does not disable another");
    require(!readCompatibility(nlohmann::json::parse(R"({"compatibility":{"1.20":false}})")).allows(589),
            "explicit 1.20 opt-out");
    const auto partial = readCompatibility(nlohmann::json::parse(
        R"({"configVersion":2,"compatibility":{"disabledProtocols":[594]}})"));
    require(!partial.allows(594) && partial.allows(589), "exclude only the requested protocol");
    auto config = nlohmann::json::parse(nativeOnly);
    config["compatibility"]["1.20"] = true;
    require(readCompatibility(config).allows(671), "explicit 1.20 opt-in");
    config["configVersion"] = 3;
    std::ofstream(root / "future.json") << config;
    Log future;
    require(!loadRuntimeConfig(root / "future.json", future).compatibility.allows(671) && future.warnings == 1,
            "unknown configuration must fail closed");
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
    std::cout << "Dual transport configuration and upgrade cases passed\n";
}
