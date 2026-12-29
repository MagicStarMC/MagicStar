#pragma once

#include "MagicStar/BackendProfile.h"
#include "MagicStar/Runtime/CompatibilityPolicy.h"
#include "nlohmann/json.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace magicstar::native {

struct RuntimeConfig {
    CompatibilityPolicy compatibility;
    int cacheMiB = 24;
    bool dualTransportRequested = false;
#if defined(MAGICSTAR_LEGACY_DISCOVERY) || defined(MAGICSTAR_MANAGED_NETHERNET)
    unsigned short netherNetJoinPort = 0;
#endif
};

inline RuntimeConfig firstRunConfig() {
    RuntimeConfig defaults;
#if MAGICSTAR_MANAGED_RAKNET_LAB
    defaults.dualTransportRequested = true;
#endif
    return defaults;
}

inline bool writeDefaultConfig(const std::filesystem::path& path) {
    const auto defaults = firstRunConfig();
    nlohmann::ordered_json config{
        {"compatibility", {{"1.21", defaults.compatibility.enable121}, {"1.26", defaults.compatibility.enable126},
                           {"disabledProtocols", defaults.compatibility.disabledProtocols}}},
        {"translationCache", true}, {"translationCacheMiB", defaults.cacheMiB},
        {"dualTransport", {{"enabled", defaults.dualTransportRequested}}}};
#if defined(MAGICSTAR_LEGACY_DISCOVERY) || defined(MAGICSTAR_MANAGED_NETHERNET)
    config["netherNetJoinPort"] = defaults.netherNetJoinPort;
#endif
    const auto text = config.dump(2) + '\n';
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) return false;
    // Exclusive creation also protects a config supplied between the initial check and this write.
    std::FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"wbx") != 0) return false;
    const auto written = std::fwrite(text.data(), 1, text.size(), file);
    return std::fclose(file) == 0 && written == text.size();
}

inline CompatibilityPolicy readCompatibility(const nlohmann::json& config) {
    CompatibilityPolicy policy;
    const auto group = config.find("compatibility");
    if (group == config.end()) return policy;
    if (!group->is_object()) throw std::invalid_argument("compatibility must be an object");
    for (const auto& [name, value] : group->items()) {
        if (name == "1.21" || name == "1.26") {
            if (!value.is_boolean()) throw std::invalid_argument("compatibility groups require true or false");
            (name == "1.21" ? policy.enable121 : policy.enable126) = value.get<bool>();
        } else if (name == "disabledProtocols") {
            if (!value.is_array()) throw std::invalid_argument("disabledProtocols must be an array");
            for (const auto& id : value) {
                if (!id.is_number_integer() || id < 1 || id > 65535 ||
                    !CompatibilityPolicy::supports(id.get<int>(), backend::kProtocol))
                    throw std::invalid_argument("disabledProtocols requires built-in legacy protocol numbers");
                policy.disabledProtocols.push_back(id.get<int>());
            }
        } else {
            throw std::invalid_argument("unknown compatibility option");
        }
    }
    return policy;
}

template<class Logger>
RuntimeConfig loadRuntimeConfig(const std::filesystem::path& path, Logger& logger) {
    RuntimeConfig settings;
    try {
        if (!std::filesystem::exists(path)) {
            if (writeDefaultConfig(path)) {
                logger.info("MagicStar created config/config.json with default settings");
                return firstRunConfig();
            }
            if (!std::filesystem::exists(path)) {
                logger.warn("MagicStar could not create config/config.json, leaving the secondary listener off");
                return settings;
            }
        }
        std::ifstream stream(path, std::ios::binary);
        const auto config = nlohmann::json::parse(stream, nullptr, false);
        if (!config.is_object()) throw std::invalid_argument("expected a readable JSON object");
        settings.compatibility = readCompatibility(config);
        if (const auto dual = config.find("dualTransport"); dual != config.end()) {
            if (dual->is_object() && dual->size() == 1 && dual->contains("enabled") &&
                dual->at("enabled").is_boolean()) {
                settings.dualTransportRequested = dual->at("enabled").get<bool>();
            } else {
                logger.warn("MagicStar invalid dualTransport settings, expected only a boolean enabled field");
            }
        }
#if defined(MAGICSTAR_LEGACY_DISCOVERY) || defined(MAGICSTAR_MANAGED_NETHERNET)
        if (const auto port = config.find("netherNetJoinPort"); port != config.end()) {
            if (!port->is_number_unsigned() || *port > 65535 || (*port != 0 && *port < 1024))
                throw std::invalid_argument("netherNetJoinPort must be 0 or an integer from 1024 to 65535");
            settings.netherNetJoinPort = port->get<unsigned short>();
        }
#endif
        const auto enabled = config.find("translationCache");
        const auto budget = config.find("translationCacheMiB");
        if ((enabled != config.end() && !enabled->is_boolean()) ||
            (budget != config.end() && (!budget->is_number_integer() || *budget < 1 || *budget > 48))) {
            logger.warn("MagicStar invalid cache settings, using direct conversion");
            settings.cacheMiB = 0;
        } else if (enabled != config.end() && !enabled->get<bool>()) {
            settings.cacheMiB = 0;
        } else if (budget != config.end()) {
            settings.cacheMiB = budget->get<int>();
        }
    } catch (const std::exception& error) {
        // A broken exclusion list must never silently reopen restricted versions.
        logger.warn("MagicStar config/config.json invalid ({}), legacy adapters disabled", error.what());
        settings.compatibility = {false, false, {}};
        settings.dualTransportRequested = false;
        settings.cacheMiB = 0;
    }
    return settings;
}

} // namespace magicstar::native
