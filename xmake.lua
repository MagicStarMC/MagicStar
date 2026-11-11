add_rules("mode.debug", "mode.release")

set_xmakever("3.0.0")
set_license("MIT")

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

option("bds_version")
    set_default("1.26.60.6")
    set_showmenu(true)
    set_description("Official BDS fixture version targeted by the server plugin")
option_end()

option("bds_sha256")
    set_default("D7B26D6C5E8F3E910F66E8CBF7E1DFDE06E570032349BF7ABDD070DEB6E9D884")
    set_showmenu(true)
    set_description("SHA-256 of the official BDS fixture")
option_end()

option("tests")
    set_default(false)
    set_showmenu(true)
    set_description("Build the pure F001 unit-test executable")
option_end()

option("p1001_login_canary")
    set_default(false)
    set_showmenu(true)
    set_description("Build the isolated p1001 login canary runtime path")
option_end()

option("latest_p1001_login_canary")
    set_default(false)
    set_showmenu(true)
    set_description("Build the isolated latest-backend p1001 Login path")
option_end()

add_requires("levilamina 26.60.6", {configs = {target_type = "server"}})
add_requires("levibuildscript 0.6.1")

if has_config("p1001_login_canary") then
    raise("The p975 login canary requires its original SDK; it has not been migrated to LeviLamina 26.60.6")
end

if is_plat("windows") then
    set_toolchains("clang-cl")
    set_runtimes("MD")
end

target("MagicStar")
    add_rules("@levibuildscript/linkrule")
    add_rules("@levibuildscript/modpacker", {
        modVersion = "0.1.0",
        modPlatform = "server"
    })
    add_packages("levilamina")
    set_kind("shared")
    set_languages("c++20")
    set_symbols("debug")
    add_headerfiles("src/**.h")
    add_files("src/**.cpp")
    add_includedirs("src")
    add_defines("LL_PLAT_S", "NOMINMAX", "UNICODE", "MAGICSTAR_CANONICAL_PROTOCOL=2225")
    if has_config("p1001_login_canary") then
        add_defines("MAGICSTAR_P1001_LOGIN_CANARY_BUILD=1")
    end
    if has_config("latest_p1001_login_canary") then
        add_defines("MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD=1")
    end

    if is_plat("windows") then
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

if has_config("tests") then
    target("magicstar_tests")
        set_kind("binary")
        set_default(false)
        set_languages("c++20")
        add_files("src/MagicStar/ProtocolRegistry.cpp", "tests/**.cpp")
        add_includedirs("src")
        if is_plat("windows") then
            add_cxflags("/W4", "/utf-8", {tools = {"clang_cl"}})
        end
end
