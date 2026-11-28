import("core.base.json")

local function load_image_profile(repository)
    return json.loadfile(path.join(repository, "config", "backend-image.json"), {pure = true})
end

local function render_header(profile, image)
    return ([=[#pragma once

// Generated from config/backend-profile.lua by xmake sync-backend-profile.
#include <string_view>

namespace magicstar::backend {

inline constexpr int kProtocol = %d;
inline constexpr std::string_view kGameVersion = %q;
inline constexpr std::string_view kBdsImageVersion = %q;
inline constexpr std::string_view kBdsImageSha256 = %q;
inline constexpr std::string_view kLeviLaminaVersion = %q;

} // namespace magicstar::backend
]=]):format(image.protocol, profile.game_version, image.bds_image_version,
            image.bds_image_sha256:upper(), profile.levilamina_version)
end

local function header_current(header, expected)
    return os.isfile(header) and io.readfile(header):gsub("\r\n", "\n") == expected
end

local function set_release_pins(manifest, profile, protocol)
    local dependencies
    for _, variant in ipairs(manifest.variants) do
        if variant.label == "server" and variant.platform == "win-x64" then
            assert(not dependencies, "tooth.json contains multiple Windows server variants")
            dependencies = variant.dependencies
        end
    end
    assert(dependencies, "tooth.json requires a Windows server variant with dependencies")

    local pins = {
        ["github.com/LiteLDev/LeviLamina"] = profile.levilamina_version,
        ["github.com/LiteLDev/bds"] = profile.bds_package_version,
        ["github.com/LiteLDev/bedrock-runtime-data"] = profile.runtime_data_version
    }
    local changed = false
    for tooth, version in pairs(pins) do
        if dependencies[tooth] ~= version then
            dependencies[tooth] = version
            changed = true
        end
    end

    local tags = manifest.info.tags
    local protocol_index
    for index, tag in ipairs(tags) do
        if tag:match("^protocol:") then
            assert(not protocol_index, "tooth.json contains multiple protocol tags")
            protocol_index = index
        end
    end
    protocol_index = protocol_index or #tags + 1
    local protocol_tag = "protocol:" .. protocol
    if tags[protocol_index] ~= protocol_tag then
        tags[protocol_index] = protocol_tag
        changed = true
    end
    return changed
end

function verify(repository, profile)
    local image = load_image_profile(repository)
    local header = path.join(repository, "src", "MagicStar", "BackendProfile.h")
    assert(header_current(header, render_header(profile, image)),
           "BackendProfile.h is out of date. Run xmake sync-backend-profile.")
    local tooth = json.loadfile(path.join(repository, "tooth.json"), {pure = true})
    assert(not set_release_pins(tooth, profile, image.protocol),
           "tooth.json backend pins differ from the profile. Run xmake sync-backend-profile.")
end

function sync(repository, profile)
    local image = load_image_profile(repository)
    local header = path.join(repository, "src", "MagicStar", "BackendProfile.h")
    local release = path.join(repository, "tooth.json")
    local tooth = json.loadfile(release, {pure = true})
    local changed = set_release_pins(tooth, profile, image.protocol)
    local expected = render_header(profile, image)
    if not header_current(header, expected) then
        io.writefile(header, expected)
    end
    if changed then
        io.writefile(release, json.encode(tooth, {pure = true, pretty = true, indent = 2}) .. "\n")
    end
end
