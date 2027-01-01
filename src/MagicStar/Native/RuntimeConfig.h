#pragma once

#include "MagicStar/BackendProfile.h"
#include "MagicStar/Runtime/CompatibilityPolicy.h"
#include "nlohmann/json.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace magicstar::native {

struct RuntimeConfig {
    CompatibilityPolicy compatibility;
    int cacheMiB = 24;
    bool legacySelfSigned = false;
    bool dualTransportRequested = false;
#if MAGICSTAR_MANAGED_RAKNET_LAB && !defined(MAGICSTAR_LEGACY_DISCOVERY)
    std::string rakNetBindIPv4{"127.0.0.1"};
#endif
#if defined(MAGICSTAR_LEGACY_DISCOVERY) || defined(MAGICSTAR_MANAGED_NETHERNET)
    unsigned short netherNetJoinPort = 0;
#endif
#ifdef MAGICSTAR_EXTERNAL_NETHERNET
    unsigned short netherNetDataPort = 0;
    std::string netherNetPublicIP;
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
        {"configVersion", 2},
        {"compatibility", {{"1.20", defaults.compatibility.enable120},
                           {"1.21", defaults.compatibility.enable121}, {"1.26", defaults.compatibility.enable126},
                           {"disabledProtocols", defaults.compatibility.disabledProtocols}}},
        {"legacySelfSigned", defaults.legacySelfSigned},
        {"translationCache", true}, {"translationCacheMiB", defaults.cacheMiB},
        {"dualTransport", {{"enabled", defaults.dualTransportRequested}}}};
#if defined(MAGICSTAR_LEGACY_DISCOVERY) || defined(MAGICSTAR_MANAGED_NETHERNET)
    config["netherNetJoinPort"] = defaults.netherNetJoinPort;
#endif
#ifdef MAGICSTAR_EXTERNAL_NETHERNET
    config["netherNetDataPort"] = defaults.netherNetDataPort;
    config["netherNetPublicIP"] = defaults.netherNetPublicIP;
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
    const auto version = config.find("configVersion");
    if (version != config.end() && (!version->is_number_integer() || (*version != 1 && *version != 2)))
        throw std::invalid_argument("unsupported configVersion");
    const auto group = config.find("compatibility");
    if (group == config.end()) return policy;
    if (!group->is_object()) throw std::invalid_argument("compatibility must be an object");
    for (const auto& [name, value] : group->items()) {
        if (name == "1.20" || name == "1.21" || name == "1.26") {
            if (!value.is_boolean()) throw std::invalid_argument("compatibility groups require true or false");
            if (name == "1.20") policy.enable120 = value.get<bool>();
            else if (name == "1.21") policy.enable121 = value.get<bool>();
            else policy.enable126 = value.get<bool>();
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
    // An unversioned 1.1 configuration with both families disabled meant
    // native-only. Migrate in memory; never overwrite the operator's file.
    if ((version == config.end() || *version == 1) && !group->contains("1.20") &&
        !policy.enable121 && !policy.enable126)
        policy.enable120 = false;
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
        if (const auto option = config.find("legacySelfSigned"); option != config.end()) {
            if (!option->is_boolean()) throw std::invalid_argument("legacySelfSigned requires true or false");
            settings.legacySelfSigned = option->get<bool>();
        }
        if (backend::kProtocol != 819 && config.contains("compatibility") &&
            !config.at("compatibility").contains("1.20")) {
            if (settings.compatibility.enable120)
                logger.info("MagicStar upgrade: 1.20 enabled by default, set compatibility.1.20=false to opt out");
            else
                logger.info("MagicStar upgrade: keeping 1.20 disabled for native-only configuration");
        }
#if MAGICSTAR_MANAGED_RAKNET_LAB && !defined(MAGICSTAR_LEGACY_DISCOVERY)
        if (const auto ip = config.find("rakNetBindIPv4"); ip != config.end()) {
            if (!ip->is_string() || ip->get_ref<const std::string&>().size() > 15 ||
                ip->get_ref<const std::string&>().empty())
                throw std::invalid_argument("rakNetBindIPv4 requires a local IPv4 address");
            settings.rakNetBindIPv4 = ip->get<std::string>();
        }
#endif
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
#ifdef MAGICSTAR_EXTERNAL_NETHERNET
        if (auto port = config.find("netherNetDataPort"); port != config.end()) {
            if (!port->is_number_unsigned() || *port > 65535 || (*port != 0 && *port < 1024)) {
                logger.warn("MagicStar invalid netherNetDataPort, leaving the secondary listener off");
                settings.dualTransportRequested = false;
            } else {
                settings.netherNetDataPort = port->get<unsigned short>();
            }
        }
        if (auto ip = config.find("netherNetPublicIP"); ip != config.end()) {
            if (!ip->is_string() || ip->get_ref<const std::string&>().size() > 15) {
                logger.warn("MagicStar invalid netherNetPublicIP, leaving the secondary listener off");
                settings.dualTransportRequested = false;
            } else {
                settings.netherNetPublicIP = ip->get<std::string>();
            }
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
        settings.compatibility = {false, false, {}, false};
        settings.legacySelfSigned = false;
        settings.dualTransportRequested = false;
        settings.cacheMiB = 0;
    }
    return settings;
}

} // namespace magicstar::native
