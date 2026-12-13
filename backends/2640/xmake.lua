add_rules("mode.debug", "mode.release")

set_xmakever("3.0.0")
set_license("MIT")

includes("config/backend-profile.lua")
local backend = magicstar_backend_profile

option("levimc_repo")
    set_default(os.getenv("MAGICSTAR_LEVIMC_REPO") or "https://github.com/LiteLDev/xmake-repo.git")
    set_showmenu(true)
    set_description("Local checkout or URL for the LeviLamina xmake repository")
option_end()

add_repositories("levimc-repo " .. (get_config("levimc_repo") or "https://github.com/LiteLDev/xmake-repo.git"))

option("target_type")
    set_default("server")
    set_showmenu(true)
    set_values("server")
option_end()

add_requires("levilamina " .. backend.levilamina_version, {configs = {target_type = "server"}})
add_requires("levibuildscript 0.6.1")

if is_plat("windows") then
    set_toolchains("clang-cl")
    set_runtimes("MD")
end

target("MagicStar")
    add_rules("magicstar.backend_profile")
    add_rules("@levibuildscript/linkrule")
    add_rules("@levibuildscript/modpacker", {
        modVersion = "0.3.0-rc.1",
        modPlatform = "server"
    })
    add_packages("levilamina")
    set_kind("shared")
    set_languages("c++20")
    set_symbols("debug")
    add_files("src/**.cpp", "../common/src/MagicStar/*.cpp",
        "../common/src/MagicStar/Native/BackendAbiValidator.cpp",
        "../common/src/MagicStar/Native/BdsImageVerifier.cpp",
        "../common/src/MagicStar/Native/NetworkIdentity.cpp",
        "../common/src/MagicStar/Native/ItemRegistryAccess.cpp",
        "../common/src/MagicStar/Native/P2168Backend*.cpp")
    add_files("../common/src/MagicStar/Native/LoadedBlockAccess.cpp")
    add_includedirs("src", "../common/src")
    add_defines("LL_PLAT_S", "NOMINMAX", "UNICODE")
    if is_plat("windows") then
        add_shflags("/PDBALTPATH:MagicStar.pdb", {force = true})
        set_exceptions("none")
        add_cxflags(
            "/EHa",
            "/utf-8",
            "/W4",
            "/w44265",
            "/w44289",
            "/w44296",
            "/w45263",
            "/w44738",
            "/EHs",
            "-Wno-microsoft-cast",
            "-Wno-invalid-offsetof",
            "-Wno-c++2b-extensions",
            "-Wno-microsoft-include",
            "-Wno-overloaded-virtual",
            "-Wno-ignored-qualifiers",
            "-Wno-missing-field-initializers",
            "-Wno-pragma-system-header-outside-header",
            {tools = {"clang_cl"}}
        )
    end
